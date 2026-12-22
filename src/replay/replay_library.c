/* V1 replay browser. Cataloging reads only the two ends of a
   recording. Selecting and saving use the same validator as playback. */
#include "replay_library.h"
#include "resources/file_crc.h"
#include <stdlib.h>

enum { REPLAY_LINE=1024, REPLAY_BYTES=256*1024*1024 };

/* Return a tentative last tick. Only a complete scan can verify it
   against the actual number and ordering of inputs. */
static unsigned replay_tail(FILE *file,fc_replay_entry *e){
    char tail[REPLAY_LINE+1];
    size_t n=e->size<REPLAY_LINE?(size_t)e->size:REPLAY_LINE;
    if(!n || fseek(file,-(long)n,SEEK_END) || fread(tail,1,n,file)!=n)return FC_REPLAY_DAMAGED;
    if(tail[n-1]!='\n')return FC_REPLAY_INCOMPLETE;
    tail[--n]=0;
    size_t start=n;
    while(start && tail[start-1]!='\n')--start;
    if(!start || n-start<10 || tail[start+9]!='Z')return FC_REPLAY_INCOMPLETE;
    const char *row=tail+start;
    if(strlen(row)!=n-start)return FC_REPLAY_DAMAGED;
    char prefix[24],reason[32],footer[128];
    snprintf(prefix,sizeof prefix,"%08x Z n=",fc_file_crc32(row+9,n-start-9));
    if(strncmp(row,prefix,13))return FC_REPLAY_DAMAGED;
    unsigned number,tick;
    if(sscanf(row+13,"%9u tick=%9u reason=%31[a-z-]",&number,&tick,reason)!=3 ||
       !tick || tick>e->size/16 || number<=tick)return FC_REPLAY_DAMAGED;
    snprintf(footer,sizeof footer,"%s%u tick=%u reason=%s",prefix,number,tick,reason);
    if(strcmp(row,footer)){
        if(strcmp(reason,"window-close"))return FC_REPLAY_DAMAGED;
        strcat(footer," pause=1");
        if(strcmp(row,footer))return FC_REPLAY_DAMAGED;
    }
    e->ticks=tick;
    return FC_REPLAY_READY;
}

static void describe(FILE *file,fc_replay_entry *e){
    e->status=FC_REPLAY_DAMAGED;
    e->ticks=0;
    if(e->size>REPLAY_BYTES || !fc_replay_read_header(file,e))return;
    e->status=replay_tail(file,e);
}

/* The read-only handle remains open and denies writers throughout the
   validator and this second pass. Do not retain the whole tape in memory. */
static char *record_fields(char row[REPLAY_LINE]){
    size_t len=strlen(row);
    if(len<16 || row[len-1]!='\n')return NULL;
    row[len-1]=0;
    char *fields=strchr(row+11,' ');
    return fields?fields+1:NULL;
}

typedef struct {
    FILE *file;
    unsigned rows,bytes;
} replay_output;

static int put_record(replay_output *out,char kind,const char *fields){
    char row[REPLAY_LINE];
    int n=snprintf(row+9,sizeof row-9,"%c n=%u %s",kind,out->rows,fields);
    if(n<=0 || n+10>=REPLAY_LINE || out->bytes+(unsigned)n+10>REPLAY_BYTES)return 0;
    snprintf(row,10,"%08x",fc_file_crc32(row+9,n));
    row[8]=' ';
    row[n+9]='\n';
    out->bytes+=(unsigned)n+10;
    ++out->rows;
    return fwrite(row,1,n+10,out->file)==(size_t)n+10;
}

static int put_note(replay_output *out,const fc_replay_mark *mark){
    static const char hex[]="0123456789abcdef";
    char fields[64+2*FC_REPLAY_NOTE_MAX];
    int n=snprintf(fields,sizeof fields,"tick=%u kind=bookmark%s",mark->tick,
                   mark->text[0]?" text=":"");
    if(n<0 || n>=64)return 0;
    for(unsigned i=0;mark->text[i];i++){
        unsigned c=(unsigned char)mark->text[i];
        if(i==FC_REPLAY_NOTE_MAX || !fc_replay_note_char(c))return 0;
        fields[n++]=hex[c>>4];
        fields[n++]=hex[c&15];
    }
    fields[n]=0;
    return put_record(out,'E',fields);
}

/* Stable order within a tick. Preserve every original row, including old
   marks beyond the browser's display limit. Bootstrap seeds precede tick 0. */
static int annotated_copy(FILE *source,FILE *dest,const fc_replay_mark *marks,unsigned count){
    if(!marks || !count || count>FC_REPLAY_MARK_LIMIT ||
       !fc_replay_validate(source) || fseek(source,0,SEEK_SET))return 0;
    const fc_replay_mark *order[FC_REPLAY_MARK_LIMIT];
    for(unsigned i=0;i<count;i++){
        unsigned j=i;
        while(j && order[j-1]->tick>marks[i].tick){
            order[j]=order[j-1];
            --j;
        }
        order[j]=marks+i;
    }
    char row[REPLAY_LINE];
    replay_output out={.file=dest};
    unsigned at=0,tick=0;
    while(fgets(row,sizeof row,source)){
        const char *fields=record_fields(row);
        if(!fields)return 0;
        char kind=row[9];
        if(strchr("TDAZ",kind) || (kind=='S' && tick)){
            while(at<count && order[at]->tick==tick)
                if(!put_note(&out,order[at++]))return 0;
        }
        if(!put_record(&out,kind,fields))return 0;
        if(kind=='T')++tick;
    }
    return at==count && feof(source) && !ferror(source) && !fflush(dest) &&
           fc_replay_validate(dest);
}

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
static int open_root(replay_root *r,unsigned legacy,int create){
    wchar_t *path=r->path;
    if(!fc_output_path(legacy?"OpenFC-replays":"OpenFCEngine-replays",path)){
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
static FILE *open_entry(replay_root *r,fc_replay_entry *e,int probe){
    if(r->id!=e->directory_id || r->volume!=e->volume || !replay_name(e->file))return NULL;
    wcscpy(r->path+r->base,e->file);
    HANDLE h=CreateFileW(r->path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    if(GetFileType(h)!=FILE_TYPE_DISK || !GetFileInformationByHandle(h,&info) ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       info.nNumberOfLinks!=1 || !file_index(&info) || info.dwVolumeSerialNumber!=r->volume ||
       (!probe && file_index(&info)!=e->file_id) ||
       join_words(info.nFileSizeHigh,info.nFileSizeLow)!=e->size ||
       file_time(info.ftLastWriteTime)!=e->modified){
        CloseHandle(h);
        return NULL;
    }
    e->file_id=file_index(&info);
    return binary_stream(h,0);
}

FILE *fc_replay_pin(const fc_replay_entry *e){
    if(!e || e->legacy>1 || e->size>REPLAY_BYTES)return NULL;
    replay_root root;
    if(!open_root(&root,e->legacy,0))return NULL;
    fc_replay_entry copy=*e;
    FILE *file=open_entry(&root,&copy,0);
    CloseHandle(root.handle);
    return file;
}

FILE *fc_replay_open(const fc_replay_entry *e){
    return e && e->status==FC_REPLAY_READY && e->size?fc_replay_pin(e):NULL;
}

static int newest(const fc_replay_entry *a,const fc_replay_entry *b){
    if(a->modified!=b->modified)return a->modified>b->modified;
    if(a->legacy!=b->legacy)return a->legacy<b->legacy;
    return wcscmp(a->file,b->file)<0;
}

static void catalog_add(fc_replay_catalog *c,const fc_replay_entry *e){
    unsigned lo=0,hi=c->count;
    while(lo<hi){
        unsigned mid=(lo+hi)/2;
        if(newest(e,&c->entries[mid]))hi=mid;
        else lo=mid+1;
    }
    if(c->count==FC_REPLAY_LIMIT)++c->omitted;
    else ++c->count;
    if(lo>=c->count)return;
    memmove(c->entries+lo+1,c->entries+lo,(c->count-lo-1)*sizeof *e);
    c->entries[lo]=*e;
}

static void catalog_dir(fc_replay_catalog *c,replay_root *r,unsigned legacy){
    wcscpy(r->path+r->base,L"*");
    WIN32_FIND_DATAW data;
    HANDLE find=FindFirstFileW(r->path,&data);
    if(find==INVALID_HANDLE_VALUE){
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)++c->errors;
        return;
    }
    do{
        if(!replay_name(data.cFileName) ||
           (data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))continue;
        fc_replay_entry e={.legacy=legacy,.directory_id=r->id,.volume=r->volume,
            .modified=file_time(data.ftLastWriteTime),
            .size=join_words(data.nFileSizeHigh,data.nFileSizeLow)};
        wcscpy(e.file,data.cFileName);
        catalog_add(c,&e);
    }while(FindNextFileW(find,&data));
    if(GetLastError()!=ERROR_NO_MORE_FILES)++c->errors;
    FindClose(find);
}

static void catalog_labels(fc_replay_entry *e){
    e->saved=!e->legacy && !_wcsnicmp(e->file,L"saved-",6);
    FILETIME utc={(DWORD)e->modified,(DWORD)(e->modified>>32)};
    SYSTEMTIME time,local;
    if(FileTimeToSystemTime(&utc,&time) && SystemTimeToTzSpecificLocalTime(NULL,&time,&local) &&
       local.wYear<=9999 && local.wMonth<=12 && local.wDay<=31 && local.wHour<=23 && local.wMinute<=59)
        snprintf(e->date,sizeof e->date,"%04u-%02u-%02u %02u:%02u",
                 local.wYear,local.wMonth,local.wDay,local.wHour,local.wMinute);
}

void fc_replay_scan(fc_replay_catalog *c){
    replay_root roots[2]={0};
    c->count=c->omitted=c->errors=0;
    for(unsigned i=0;i<2;++i){
        if(open_root(roots+i,i,0))catalog_dir(c,roots+i,i);
        else if(GetLastError()!=ERROR_FILE_NOT_FOUND && GetLastError()!=ERROR_PATH_NOT_FOUND)++c->errors;
    }
    unsigned kept=0;
    for(unsigned i=0;i<c->count;++i){
        fc_replay_entry *e=c->entries+i;
        FILE *file=open_entry(roots+e->legacy,e,1);
        if(!file){++c->errors;continue;}
        describe(file,e);
        fclose(file);
        catalog_labels(e);
        c->entries[kept++]=*e;
    }
    c->count=kept;
    for(unsigned i=0;i<2;++i)if(roots[i].handle)CloseHandle(roots[i].handle);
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

static int save_stream(replay_root *root,FILE *source,const fc_replay_mark *marks,
                       unsigned count,fc_replay_entry *saved){
    SYSTEMTIME now;
    GetSystemTime(&now);
    wchar_t *name=root->path+root->base;
    HANDLE h=INVALID_HANDLE_VALUE;
    int n;
    for(unsigned attempt=0;attempt<64;attempt++){
        n=swprintf(name,128,L"saved-%04u%02u%02u-%02u%02u%02u-%03u-%lu-%u.fcr",
            now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond,
            now.wMilliseconds,GetCurrentProcessId(),attempt);
        if(n<4 || n>=128)return FC_SAVE_FAILED;
        if(GetFileAttributesW(root->path)!=INVALID_FILE_ATTRIBUTES)continue;
        wcscpy(name+n-3,L"tmp");
        h=CreateFileW(root->path,GENERIC_READ|GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,
                      FILE_ATTRIBUTE_NORMAL,NULL);
        if(h!=INVALID_HANDLE_VALUE)break;
        if(GetLastError()!=ERROR_FILE_EXISTS && GetLastError()!=ERROR_ALREADY_EXISTS)return FC_SAVE_FAILED;
    }
    if(h==INVALID_HANDLE_VALUE)return FC_SAVE_FAILED;
    FILE *dest=binary_stream(h,1);
    if(!dest){DeleteFileW(root->path);return FC_SAVE_FAILED;}
    BY_HANDLE_FILE_INFORMATION info;
    int ok=annotated_copy(source,dest,marks,count) && FlushFileBuffers(h) &&
           GetFileInformationByHandle(h,&info) && file_index(&info) && info.nNumberOfLinks==1;
    wcscpy(name+n-3,L"fcr");
    if(!ok || !publish(h,root->path)){
        FILE_DISPOSITION_INFO remove={TRUE};
        SetFileInformationByHandle(h,FileDispositionInfo,&remove,sizeof remove);
        fclose(dest);
        return FC_SAVE_FAILED;
    }
    /* The validated, flushed copy now has its final name. No error below
       can safely request a second write. Preserve its identity for rescan. */
    if(saved)*saved=(fc_replay_entry){.volume=root->volume,.file_id=file_index(&info)};
    if(fclose(dest))return FC_SAVE_REFRESH;
    if(!saved)return FC_SAVE_DONE;
    /* Windows may defer the final write timestamp until the writer closes. */
    WIN32_FILE_ATTRIBUTE_DATA a;
    if(!GetFileAttributesExW(root->path,GetFileExInfoStandard,&a))return FC_SAVE_REFRESH;
    fc_replay_entry e={.directory_id=root->id,.volume=root->volume,.file_id=file_index(&info),
        .size=join_words(info.nFileSizeHigh,info.nFileSizeLow),.modified=file_time(a.ftLastWriteTime)};
    wcscpy(e.file,name);
    FILE *file=open_entry(root,&e,0);
    if(!file)return FC_SAVE_REFRESH;
    describe(file,&e);
    if(fclose(file) || e.status!=FC_REPLAY_READY)return FC_SAVE_REFRESH;
    catalog_labels(&e);
    *saved=e;
    return FC_SAVE_DONE;
}

int fc_replay_save(const fc_replay_entry *entry,const fc_replay_mark *marks,
                   unsigned count,fc_replay_entry *saved){
    if(!marks || !count || count>FC_REPLAY_MARK_LIMIT)return FC_SAVE_FAILED;
    FILE *source=fc_replay_open(entry);
    if(!source)return FC_SAVE_FAILED;
    replay_root root;
    int result=FC_SAVE_FAILED;
    if(open_root(&root,0,1)){
        result=save_stream(&root,source,marks,count,saved);
        CloseHandle(root.handle);
    }
    fclose(source);
    return result;
}

#include "replay_retention_impl.h"
#endif
