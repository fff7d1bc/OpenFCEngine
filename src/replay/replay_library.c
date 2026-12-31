/* Native replay files. Keep directory handles pinned during enumeration
   and use the exact file identity for every subsequent open or removal.
   A prepared copy is private until a no-overwrite publication succeeds. */
#include "replay_storage.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef void (*AddEntry)(void *context,const fc_replay_file *item);
typedef void (*ReadEntries)(void *context,void *roots);

#if defined(_WIN32) || defined(FC_DESKTOP_PLAYER)
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include "platform/win_output.h"
#include <io.h>
#include <fcntl.h>
#include <stddef.h>

typedef struct {
    HANDLE handle;
    uint64_t id;
    DWORD volume;
    wchar_t path[FC_OUTPUT_CAP+260];
    size_t base;
} replay_root;

static uint64_t join_words(DWORD hi,DWORD lo){
    return ((uint64_t)hi<<32)|lo;
}
static uint64_t file_index(const BY_HANDLE_FILE_INFORMATION *i){
    return join_words(i->nFileIndexHigh,i->nFileIndexLow);
}
static uint64_t file_time(FILETIME t){
    return join_words(t.dwHighDateTime,t.dwLowDateTime);
}

/* Pin the actual root without following a junction. Always use extended
   paths, including for names imported from a case-sensitive filesystem. */
static int open_root(replay_root *r,const char *folder,int create){
    wchar_t *path=r->path;
    if(!folder || !fc_output_path(folder,path)){
        SetLastError(ERROR_INVALID_NAME);
        return 0;
    }
    if(wcsncmp(path,L"\\\\?\\",4)){
        int unc=!wcsncmp(path,L"\\\\",2);
        const wchar_t *prefix=unc?L"\\\\?\\UNC\\":L"\\\\?\\";
        wchar_t *start=path+(unc?2:0);
        memmove(path+wcslen(prefix),start,(wcslen(start)+1)*sizeof *path);
        memcpy(path,prefix,wcslen(prefix)*sizeof *path);
    }
    if(create && !CreateDirectoryW(path,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    HANDLE h=CreateFileW(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
            NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return 0;
    BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileInformationByHandle(h,&info) || !file_index(&info) ||
       !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
       (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)){
        CloseHandle(h);
        SetLastError(ERROR_INVALID_NAME);
        return 0;
    }
    r->id=file_index(&info);
    r->volume=info.dwVolumeSerialNumber;
    r->handle=h;
    wcscat(path,L"\\");
    r->base=wcslen(path);
    return 1;
}

static int replay_name(const wchar_t *name){
    unsigned n=0;
    while(n<256 && name[n]){
        unsigned c=name[n++];
        if(c<32 || wcschr(L":/\\<>\"|?*",c))return 0;
        if(c>=0xd800 && c<0xe000){
            if(c>=0xdc00 || n==256 || name[n]<0xdc00 || name[n]>=0xe000)return 0;
            ++n;
        }
    }
    return n>=4 && n<256 && !_wcsicmp(name+n-4,L".fcr");
}

static FILE *binary_stream(HANDLE h,int write){
    int fd=_open_osfhandle((intptr_t)h,(write?_O_RDWR:_O_RDONLY)|_O_BINARY|_O_NOINHERIT);
    if(fd<0){CloseHandle(h);return NULL;}
    FILE *file=_fdopen(fd,write?"w+b":"rb");
    if(!file)_close(fd);
    return file;
}

/* Probe only the most recent catalog entries. Once selected, the directory,
   volume, file identity, size and timestamp must all match the snapshot. */
static FILE *open_entry(replay_root *r,const fc_replay_file *e,uint64_t *discover){
    if(r->id!=e->directory_id || r->volume!=e->volume || !replay_name(e->file))return NULL;
    wcscpy(r->path+r->base,e->file);
    HANDLE h=CreateFileW(r->path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    if(GetFileType(h)!=FILE_TYPE_DISK || !GetFileInformationByHandle(h,&info) ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       info.nNumberOfLinks!=1 || !file_index(&info) || info.dwVolumeSerialNumber!=r->volume ||
       (!discover && file_index(&info)!=e->file_id) ||
       join_words(info.nFileSizeHigh,info.nFileSizeLow)!=e->size ||
       file_time(info.ftLastWriteTime)!=e->modified){
        CloseHandle(h);
        return NULL;
    }
    if(discover)*discover=file_index(&info);
    return binary_stream(h,0);
}

static unsigned catalog_dir(void *context,replay_root *r,unsigned legacy,AddEntry add){
    wcscpy(r->path+r->base,L"*");
    WIN32_FIND_DATAW data;
    HANDLE find=FindFirstFileW(r->path,&data);
    if(find==INVALID_HANDLE_VALUE)return GetLastError()!=ERROR_FILE_NOT_FOUND;
    do{
        if(!replay_name(data.cFileName) ||
           (data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))continue;
        fc_replay_file e={.legacy=legacy,.directory_id=r->id,.volume=r->volume,
            .modified=file_time(data.ftLastWriteTime),
            .size=join_words(data.nFileSizeHigh,data.nFileSizeLow)};
        wcscpy(e.file,data.cFileName);
        add(context,&e);
    }while(FindNextFileW(find,&data));
    unsigned error=GetLastError()!=ERROR_NO_MORE_FILES;
    FindClose(find);
    return error;
}

static void catalog_date(fc_replay_file *e){
    FILETIME utc={(DWORD)e->modified,(DWORD)(e->modified>>32)};
    SYSTEMTIME time,local;
    if(FileTimeToSystemTime(&utc,&time) && SystemTimeToTzSpecificLocalTime(NULL,&time,&local) &&
       local.wYear<=9999 && local.wMonth<=12 && local.wDay<=31 && local.wHour<=23 && local.wMinute<=59)
        snprintf(e->date,sizeof e->date,"%04u-%02u-%02u %02u:%02u",
                 local.wYear,local.wMonth,local.wDay,local.wHour,local.wMinute);
}

/* A scan learns the file id. A later selection must match that id.
   The roots pointer is valid only inside the enumeration callback. */
FILE *fc_probe_recording(void *roots,fc_replay_file *e){
    if(!roots || e->legacy>1)return NULL;
    FILE *file=open_entry((replay_root *)roots+e->legacy,e,&e->file_id);
    if(file)catalog_date(e);
    return file;
}

FILE *fc_pin_recording(const char *folder,const fc_replay_file *e){
    if(e->legacy>1 || e->size>REPLAY_BYTES)return NULL;
    replay_root root;
    if(!open_root(&root,folder,0))return NULL;
    FILE *file=open_entry(&root,e,NULL);
    CloseHandle(root.handle);
    return file;
}

unsigned fc_enumerate_replays(void *context,const char *const folders[2],
                              AddEntry add,ReadEntries read_entries){
    replay_root roots[2]={0};
    unsigned errors=0;
    for(unsigned i=0;i<2;++i){
        if(open_root(roots+i,folders[i],0))errors+=catalog_dir(context,roots+i,i,add);
        else if(GetLastError()!=ERROR_FILE_NOT_FOUND && GetLastError()!=ERROR_PATH_NOT_FOUND)++errors;
    }
    read_entries(context,roots);
    for(unsigned i=0;i<2;++i)if(roots[i].handle)CloseHandle(roots[i].handle);
    return errors;
}

/* Rename by handle. There is no interval in which the verified temporary
   file can be replaced, and a pre-existing destination is never overwritten. */
static int publish(HANDLE h,const wchar_t *path){
    size_t bytes=wcslen(path)*sizeof *path;
    size_t length=sizeof(FILE_RENAME_INFO)+bytes;
    FILE_RENAME_INFO *info=calloc(1,length);
    if(!info)return 0;
    info->FileNameLength=(DWORD)bytes;
    memcpy(info->FileName,path,bytes);
    int ok=SetFileInformationByHandle(h,FileRenameInfo,info,(DWORD)length);
    free(info);
    return ok;
}

typedef struct {
    replay_root root;
    FILE *dest;
    HANDLE handle;
    wchar_t name[64];
} pending_copy;

void *fc_prepare_replay_copy(const char *folder,uint64_t *id){
    (void)id;
    pending_copy *copy=calloc(1,sizeof *copy);
    if(!copy)return NULL;
    if(!open_root(&copy->root,folder,1)){free(copy);return NULL;}
    return copy;
}

/* Return 1 with an exclusive stream, 0 to try another name, -1 to stop.
   All attempts share the same checked and pinned directory. */
int fc_reserve_replay_copy(void *token,const char *final,const char *temp,FILE **out){
    pending_copy *copy=token;
    replay_root *root=&copy->root;
    wchar_t *leaf=root->path+root->base;
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,final,-1,copy->name,64))return -1;
    wcscpy(leaf,copy->name);
    if(GetFileAttributesW(root->path)!=INVALID_FILE_ATTRIBUTES)return 0;
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,temp,-1,leaf,64))return -1;
    HANDLE h=CreateFileW(root->path,GENERIC_READ|GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE){
        DWORD error=GetLastError();
        return error==ERROR_FILE_EXISTS || error==ERROR_ALREADY_EXISTS?0:-1;
    }
    FILE *dest=binary_stream(h,1);
    if(!dest){DeleteFileW(root->path);return -1;}
    *out=copy->dest=dest;
    copy->handle=h;
    return 1;
}

static int publish_copy(pending_copy *copy,int valid,fc_replay_file *saved,FILE **verify){
    FILE *dest=copy->dest;
    HANDLE h=copy->handle;
    replay_root *root=&copy->root;
    BY_HANDLE_FILE_INFORMATION info;
    int ok=valid && FlushFileBuffers(h) &&
           GetFileInformationByHandle(h,&info) && file_index(&info) && info.nNumberOfLinks==1;
    wcscpy(root->path+root->base,copy->name);
    if(!ok || !publish(h,root->path)){
        FILE_DISPOSITION_INFO remove={TRUE};
        SetFileInformationByHandle(h,FileDispositionInfo,&remove,sizeof remove);
        fclose(dest);
        return FC_SAVE_FAILED;
    }
    /* The validated, flushed copy now has its final name. No error below
       can safely request a second write. Preserve its identity for rescan. */
    if(saved)*saved=(fc_replay_file){.volume=root->volume,.file_id=file_index(&info)};
    if(fclose(dest))return FC_SAVE_REFRESH;
    if(!saved)return FC_SAVE_DONE;
    /* Windows may defer the final write timestamp until the writer closes. */
    WIN32_FILE_ATTRIBUTE_DATA a;
    if(!GetFileAttributesExW(root->path,GetFileExInfoStandard,&a))return FC_SAVE_REFRESH;
    fc_replay_file e={.directory_id=root->id,.volume=root->volume,.file_id=file_index(&info),
        .size=join_words(info.nFileSizeHigh,info.nFileSizeLow),.modified=file_time(a.ftLastWriteTime)};
    wcscpy(e.file,root->path+root->base);
    FILE *file=open_entry(root,&e,NULL);
    if(!file)return FC_SAVE_REFRESH;
    catalog_date(&e);
    *verify=file;
    *saved=e;
    return FC_SAVE_DONE;
}

int fc_finish_replay_copy(void *token,int valid,fc_replay_file *saved,FILE **verify){
    pending_copy *copy=token;
    int result=copy->dest?publish_copy(copy,valid,saved,verify):FC_SAVE_FAILED;
    CloseHandle(copy->root.handle);
    free(copy);
    return result;
}

#include "replay_storage_win.h"
#else
#include <dirent.h>
#include <limits.h>
#include <errno.h>
#include <sys/file.h>
#ifndef __APPLE__
#include <sys/random.h>
#endif
#include <string.h>
#include <strings.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>

static int replay_dir(const char *path,int create){
    if(!path){errno=EINVAL;return -1;}
    if(create && mkdir(path,0700) && errno!=EEXIST)return -1;
    return open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
}
static uint64_t modified(const struct stat *st){
#ifdef __APPLE__
    struct timespec time=st->st_mtimespec;
#else
    struct timespec time=st->st_mtim;
#endif
    return time.tv_sec*UINT64_C(1000000000)+time.tv_nsec;
}
static int replay_name(const char *name){
    size_t n=strlen(name);
    return n>4 && !strchr(name,'/') && !strchr(name,'\\') && !strcasecmp(name+n-4,".fcr");
}
static int matched(const fc_replay_file *e,const struct stat *st){
    return S_ISREG(st->st_mode) && st->st_nlink==1 && e->file_id==st->st_ino &&
        e->volume==(uint32_t)st->st_dev && e->modified==modified(st) && e->size==(uint64_t)st->st_size;
}
static int pinned_dir(const char *folder,const fc_replay_file *e,char name[PATH_MAX]){
    struct stat st;
    if(!e || e->legacy>1 || e->size>REPLAY_BYTES || e->file[255] ||
       wcstombs(name,e->file,PATH_MAX)>=PATH_MAX || !replay_name(name))return -1;
    int dir=replay_dir(folder,0);
    if(dir<0)return -1;
    if(!fstat(dir,&st) && e->directory_id==st.st_ino && e->volume==(uint32_t)st.st_dev)return dir;
    close(dir);
    return -1;
}
FILE *fc_pin_recording(const char *folder,const fc_replay_file *e){
    char name[PATH_MAX];
    int dir=pinned_dir(folder,e,name);
    if(dir<0)return NULL;
    int fd=openat(dir,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    close(dir);
    if(fd<0)return NULL;
    struct stat st;
    FILE *f=NULL;
    if(!fstat(fd,&st) && matched(e,&st) && !flock(fd,LOCK_SH|LOCK_NB))f=fdopen(fd,"rb");
    if(!f)close(fd);
    return f;
}
static unsigned scan_dir(void *context,const char *folder,unsigned legacy,AddEntry add){
    int fd=replay_dir(folder,0);
    if(fd<0)return errno!=ENOENT;
    struct stat parent;
    DIR *dir=!fstat(fd,&parent)?fdopendir(fd):NULL;
    if(!dir){close(fd);return 1;}
    for(;;){
        errno=0;
        struct dirent *row=readdir(dir);
        if(!row)break;
        const char *name=row->d_name;
        struct stat st;
        if(!replay_name(name) || fstatat(fd,name,&st,AT_SYMLINK_NOFOLLOW) ||
           !S_ISREG(st.st_mode) || st.st_nlink!=1 || st.st_size>REPLAY_BYTES)continue;
        fc_replay_file e={.legacy=legacy,.directory_id=parent.st_ino,.volume=(uint32_t)parent.st_dev,
                           .file_id=st.st_ino,.size=st.st_size,.modified=modified(&st)};
        if(mbstowcs(e.file,name,256)>=256)continue;
        struct tm local;
        if(localtime_r(&st.st_mtime,&local))strftime(e.date,sizeof e.date,"%Y-%m-%d %H:%M",&local);
        add(context,&e);
    }
    unsigned error=errno!=0;
    closedir(dir);
    return error;
}
unsigned fc_enumerate_replays(void *context,const char *const folders[2],
                              AddEntry add,ReadEntries read_entries){
    unsigned errors=0;
    for(unsigned i=0;i<2;++i)errors+=scan_dir(context,folders[i],i,add);
    read_entries(context,NULL);
    return errors;
}
/* A competing save must never replace an existing recording. */
static int publish(int dir,const char *temporary,const char *name){
#ifdef __APPLE__
    return renameatx_np(dir,temporary,dir,name,RENAME_EXCL)==0;
#else
    return renameat2(dir,temporary,dir,name,RENAME_NOREPLACE)==0;
#endif
}

static int save_id(uint64_t *id){
#ifdef __APPLE__
    *id=((uint64_t)arc4random()<<32)|arc4random();
    return 1;
#else
    /* Linux before glibc 2.36 has getrandom but lacks arc4random. */
    ssize_t n;
    do n=getrandom(id,sizeof *id,0);while(n<0 && errno==EINTR);
    return n==(ssize_t)sizeof *id;
#endif
}

typedef struct {
    int dir;
    FILE *dest;
    char tmp[64],name[64];
} pending_copy;

void *fc_prepare_replay_copy(const char *folder,uint64_t *id){
    pending_copy *copy=calloc(1,sizeof *copy);
    if(!copy)return NULL;
    copy->dir=replay_dir(folder,1);
    if(copy->dir<0 || !save_id(id)){
        if(copy->dir>=0)close(copy->dir);
        free(copy);
        return NULL;
    }
    return copy;
}

int fc_reserve_replay_copy(void *token,const char *final,const char *temp,FILE **out){
    pending_copy *copy=token;
    if(strlen(temp)>=sizeof copy->tmp || strlen(final)>=sizeof copy->name)return -1;
    strcpy(copy->tmp,temp);
    strcpy(copy->name,final);
    int fd=openat(copy->dir,copy->tmp,O_CREAT|O_EXCL|O_RDWR|O_CLOEXEC,0600);
    if(fd<0)return errno==EEXIST?0:-1;
    FILE *dest=fdopen(fd,"w+b");
    if(!dest){
        close(fd);
        unlinkat(copy->dir,copy->tmp,0);
        return -1;
    }
    *out=copy->dest=dest;
    return 1;
}

int fc_finish_replay_copy(void *token,int valid,fc_replay_file *saved,FILE **verify){
    (void)verify;
    pending_copy *copy=token;
    int result=FC_SAVE_FAILED;
    if(!copy->dest){
        close(copy->dir);
        free(copy);
        return FC_SAVE_FAILED;
    }
    int fd=fileno(copy->dest);
    struct stat st;
    int ok=valid && !fsync(fd) && !fstat(fd,&st) && st.st_nlink==1;
    if(fclose(copy->dest))ok=0;
    if(ok && publish(copy->dir,copy->tmp,copy->name)){
        if(saved)*saved=(fc_replay_file){.file_id=st.st_ino,.volume=(uint32_t)st.st_dev};
        result=FC_SAVE_DONE;
    }else unlinkat(copy->dir,copy->tmp,0);
    close(copy->dir);
    free(copy);
    return result;
}
int fc_unlink_recording(const char *folder,const fc_replay_file *e,FILE *pin){
    if(!pin)return FC_DELETE_FAILED;
    int result=FC_DELETE_FAILED;
    char name[PATH_MAX];
    int dir=pinned_dir(folder,e,name);
    if(dir>=0){
        int fd=fileno(pin);
        struct stat st;
        if(!flock(fd,LOCK_EX|LOCK_NB) && !fstat(fd,&st) && matched(e,&st) &&
           !fstatat(dir,name,&st,AT_SYMLINK_NOFOLLOW) && matched(e,&st) &&
           !unlinkat(dir,name,0))result=FC_DELETE_DONE;
        close(dir);
    }
    fclose(pin);
    return result;
}
#endif
#endif
