/* Keep OS paths, regular-file checks, exclusive creation and atomic
   filesystem primitives here. The Rust owner orders the transaction. */
#if defined(__APPLE__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#elif !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "profile_store.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

_Static_assert(sizeof(fc_profile_store)==4104 && _Alignof(fc_profile_store)==4 &&
               offsetof(fc_profile_store,directory)==0 && offsetof(fc_profile_store,initialized)==4096 &&
               offsetof(fc_profile_store,unrecovered)==4100,"profile path and status words");

/* The per-write native state mirrors profile_ffi/publication.rs. */
typedef struct {
#ifdef _WIN32
    HANDLE file;
    wchar_t target[FC_PROFILE_PATH_BYTES],temp[FC_PROFILE_PATH_BYTES];
#else
    int dir,file;
#endif
} Pending;

/* Rust closes the handles written here. Reversing two descriptors or
   paths would preserve the structure size. Check their positions too. */
#ifdef _WIN32
_Static_assert(sizeof(Pending)==16392 && _Alignof(Pending)==8 &&
               offsetof(Pending,file)==0 && offsetof(Pending,target)==8 &&
               offsetof(Pending,temp)==8200,"profile handle and publication paths");
#else
_Static_assert(sizeof(Pending)==8 && _Alignof(Pending)==4 &&
               offsetof(Pending,dir)==0 && offsetof(Pending,file)==4,
               "profile directory and temporary file descriptors");
#endif

#ifdef _WIN32
/* UTF-8 is only a public storage representation. All Windows path operations
 * use wide APIs, including non-ASCII executable directories. */
static int to_wide(const char *s,wchar_t *w,size_t n) {
    return MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,w,(int)n)>0;
}
static int path_of(const fc_profile_store *s,const char *name,wchar_t out[FC_PROFILE_PATH_BYTES]) {
    char path[FC_PROFILE_PATH_BYTES];
    int n=snprintf(path,sizeof path,"%s/%s",s->directory,name);
    return n>0 && (size_t)n<sizeof path && to_wide(path,out,FC_PROFILE_PATH_BYTES);
}
static fc_profile_status root_ready(const fc_profile_store *s,int create) {
    wchar_t path[FC_PROFILE_PATH_BYTES];
    if(!to_wide(s->directory,path,FC_PROFILE_PATH_BYTES)) return FC_PROFILE_INVALID;
    DWORD a=GetFileAttributesW(path);
    if(a==INVALID_FILE_ATTRIBUTES) {
        DWORD e=GetLastError();
        if(e!=ERROR_FILE_NOT_FOUND && e!=ERROR_PATH_NOT_FOUND) return FC_PROFILE_IO;
        if(!create) return FC_PROFILE_EMPTY;
        if(!CreateDirectoryW(path,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return FC_PROFILE_IO;
        a=GetFileAttributesW(path);
    }
    if(a==INVALID_FILE_ATTRIBUTES) return FC_PROFILE_IO;
    if((a&FILE_ATTRIBUTE_REPARSE_POINT) || !(a&FILE_ATTRIBUTE_DIRECTORY)) return FC_PROFILE_INVALID;
    return FC_PROFILE_OK;
}
fc_profile_status fc_read_profile_file(const fc_profile_store *s,const char *name,uint8_t *out,uint32_t count) {
    fc_profile_status status=root_ready(s,0); if(status!=FC_PROFILE_OK) return status;
    wchar_t path[FC_PROFILE_PATH_BYTES]; if(!path_of(s,name,path)) return FC_PROFILE_INVALID;
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(f==INVALID_HANDLE_VALUE) {
        DWORD e=GetLastError(); return e==ERROR_FILE_NOT_FOUND ? FC_PROFILE_EMPTY : FC_PROFILE_IO;
    }
    BY_HANDLE_FILE_INFORMATION info; LARGE_INTEGER size; DWORD got=0;
    status=FC_PROFILE_IO;
    if(!GetFileInformationByHandle(f,&info)) goto done;
    if(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) { status=FC_PROFILE_INVALID; goto done; }
    if(!GetFileSizeEx(f,&size)) goto done;
    if(size.QuadPart!=count) { status=FC_PROFILE_CORRUPT; goto done; }
    if(ReadFile(f,out,count,&got,NULL) && got==count) status=FC_PROFILE_OK;
done:
    if(!CloseHandle(f) && status==FC_PROFILE_OK) status=FC_PROFILE_IO;
    return status;
}
fc_profile_status fc_profile_target(const fc_profile_store *store,const char *name,int overwrite,
                                    Pending *p,uint32_t *pid) {
    fc_profile_status status=root_ready(store,1);
    if(status!=FC_PROFILE_OK)return status;
    if(!path_of(store,name,p->target))return FC_PROFILE_INVALID;
    DWORD attr=GetFileAttributesW(p->target);
    if(attr!=INVALID_FILE_ATTRIBUTES){
        if(attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))return FC_PROFILE_INVALID;
        if(!overwrite)return FC_PROFILE_EXISTS;
    }
    *pid=GetCurrentProcessId();
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_create(Pending *p,const fc_profile_store *store,const char *temp){
    if(!path_of(store,temp,p->temp))return FC_PROFILE_INVALID;
    p->file=CreateFileW(p->temp,GENERIC_WRITE,0,NULL,CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH,NULL);
    if(p->file!=INVALID_HANDLE_VALUE)return FC_PROFILE_OK;
    DWORD error=GetLastError();
    return error==ERROR_FILE_EXISTS || error==ERROR_ALREADY_EXISTS?FC_PROFILE_EXISTS:FC_PROFILE_IO;
}
int fc_profile_put(const Pending *p,const uint8_t *bytes,uint32_t n){
    DWORD wrote=0;
    return WriteFile(p->file,bytes,n,&wrote,NULL) && wrote==n;
}
fc_profile_status fc_profile_publish(const Pending *p,const char *name,const char *temp,int overwrite){
    (void)name;
    (void)temp;
    if(MoveFileExW(p->temp,p->target,MOVEFILE_WRITE_THROUGH|(overwrite?MOVEFILE_REPLACE_EXISTING:0)))
        return FC_PROFILE_OK;
    DWORD error=GetLastError();
    return !overwrite && (error==ERROR_FILE_EXISTS || error==ERROR_ALREADY_EXISTS)?
        FC_PROFILE_EXISTS:FC_PROFILE_IO;
}
int fc_profile_discard(const Pending *p,const char *temp){
    (void)temp;
    return DeleteFileW(p->temp)!=0;
}
#else
static fc_profile_status root_ready(const fc_profile_store *s,int create) {
    struct stat st;
    if(lstat(s->directory,&st)) {
        if(errno!=ENOENT) return FC_PROFILE_IO;
        if(!create) return FC_PROFILE_EMPTY;
        int created=mkdir(s->directory,0700)==0;
        if(!created && errno!=EEXIST) return FC_PROFILE_IO;
        if(created) {
            char parent[FC_PROFILE_PATH_BYTES]; memcpy(parent,s->directory,strlen(s->directory)+1);
            char *slash=strrchr(parent,'/'); if(!slash) return FC_PROFILE_INVALID;
            if(slash==parent) slash[1]=0; else *slash=0;
            int fd=open(parent,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
            if(fd<0) return FC_PROFILE_IO;
            int flushed=fsync(fd)==0; if(close(fd)) flushed=0;
            if(!flushed) return FC_PROFILE_IO;
        }
        if(lstat(s->directory,&st)) return FC_PROFILE_IO;
    }
    return S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode) ? FC_PROFILE_OK : FC_PROFILE_INVALID;
}
static int directory_fd(const fc_profile_store *s) {
    return open(s->directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
}
fc_profile_status fc_read_profile_file(const fc_profile_store *s,const char *name,uint8_t *out,uint32_t count) {
    fc_profile_status status=root_ready(s,0); if(status!=FC_PROFILE_OK) return status;
    int dir=directory_fd(s); if(dir<0) return FC_PROFILE_IO;
    int fd=openat(dir,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC); int error=errno; close(dir);
    if(fd<0) return error==ENOENT ? FC_PROFILE_EMPTY : error==ELOOP ? FC_PROFILE_INVALID : FC_PROFILE_IO;
    struct stat st; status=FC_PROFILE_IO;
    if(fstat(fd,&st)) goto done;
    if(!S_ISREG(st.st_mode)) { status=FC_PROFILE_INVALID; goto done; }
    if(st.st_size!=count) { status=FC_PROFILE_CORRUPT; goto done; }
    size_t off=0;
    while(off<count) { ssize_t n=read(fd,out+off,count-off); if(n<0 && errno==EINTR) continue; if(n<=0) goto done; off+=(size_t)n; }
    { uint8_t extra; ssize_t n; do n=read(fd,&extra,1); while(n<0 && errno==EINTR); if(n!=0) { status=n>0?FC_PROFILE_CORRUPT:FC_PROFILE_IO; goto done; } }
    status=FC_PROFILE_OK;
done:
    if(close(fd) && status==FC_PROFILE_OK) status=FC_PROFILE_IO;
    return status;
}
fc_profile_status fc_profile_target(const fc_profile_store *store,const char *name,int overwrite,
                                    Pending *p,uint32_t *pid){
    fc_profile_status status=root_ready(store,1);
    if(status!=FC_PROFILE_OK)return status;
    int dir=directory_fd(store);
    if(dir<0)return FC_PROFILE_IO;
    struct stat st;
    if(!fstatat(dir,name,&st,AT_SYMLINK_NOFOLLOW)){
        if(!S_ISREG(st.st_mode))status=FC_PROFILE_INVALID;
        else if(!overwrite)status=FC_PROFILE_EXISTS;
    }else if(errno!=ENOENT)status=FC_PROFILE_IO;
    if(status!=FC_PROFILE_OK){
        close(dir);
        return status;
    }
    p->dir=dir;
    *pid=(uint32_t)getpid();
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_create(Pending *p,const fc_profile_store *store,const char *temp){
    (void)store;
    p->file=openat(p->dir,temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(p->file>=0)return FC_PROFILE_OK;
    return errno==EEXIST?FC_PROFILE_EXISTS:FC_PROFILE_IO;
}
int fc_profile_put(const Pending *p,const uint8_t *bytes,uint32_t n){
    size_t off=0;
    while(off<n){
        ssize_t wrote=write(p->file,bytes+off,n-off);
        if(wrote<0 && errno==EINTR)continue;
        if(wrote<=0)return 0;
        off+=(size_t)wrote;
    }
    return 1;
}
fc_profile_status fc_profile_publish(const Pending *p,const char *name,const char *temp,int overwrite){
    if(overwrite)return renameat(p->dir,temp,p->dir,name)?FC_PROFILE_IO:FC_PROFILE_OK;
    if(linkat(p->dir,temp,p->dir,name,0)==0)return FC_PROFILE_OK;
    return errno==EEXIST?FC_PROFILE_EXISTS:FC_PROFILE_IO;
}
int fc_profile_discard(const Pending *p,const char *temp){
    return !unlinkat(p->dir,temp,0);
}
#endif

fc_profile_status fc_profile_executable(char path[FC_PROFILE_PATH_BYTES]){
#ifdef _WIN32
    wchar_t wide[FC_PROFILE_PATH_BYTES];
    DWORD n=GetModuleFileNameW(NULL,wide,FC_PROFILE_PATH_BYTES);
    if(!n || n>=FC_PROFILE_PATH_BYTES)return FC_PROFILE_IO;
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,-1,path,FC_PROFILE_PATH_BYTES,NULL,NULL))
        return FC_PROFILE_IO;
#elif defined(__APPLE__)
    char raw[FC_PROFILE_PATH_BYTES];
    uint32_t n=sizeof raw;
    if(_NSGetExecutablePath(raw,&n) || !realpath(raw,path))return FC_PROFILE_IO;
#else
    ssize_t n=readlink("/proc/self/exe",path,FC_PROFILE_PATH_BYTES-1);
    if(n<=0 || (size_t)n>=FC_PROFILE_PATH_BYTES-1)return FC_PROFILE_IO;
    path[n]=0;
#endif
    return FC_PROFILE_OK;
}

fc_profile_status fc_probe_profile_folder(const fc_profile_store *store){
    return root_ready(store,0);
}

void fc_remove_profile_file(const fc_profile_store *s,const char *name){
#ifdef _WIN32
    wchar_t path[FC_PROFILE_PATH_BYTES];
    if(path_of(s,name,path))DeleteFileW(path);
#else
    int dir=directory_fd(s);
    if(dir>=0){unlinkat(dir,name,0);fsync(dir);close(dir);}
#endif
}

uint64_t fc_profile_time(void){
    time_t now=time(NULL);
    return now<0?0:(uint64_t)now;
}
void fc_profile_utc(uint64_t seconds,char out[32]){
    time_t stamp=(time_t)seconds;
    struct tm utc;
#ifdef _WIN32
    int valid=gmtime_s(&utc,&stamp)==0;
#else
    int valid=gmtime_r(&stamp,&utc)!=NULL;
#endif
    if(!valid || !strftime(out,32,"%Y-%m-%d %H:%M UTC",&utc))strcpy(out,"UTC time unavailable");
}
