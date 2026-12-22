/* Included by replay_library.c. Only a live writer can enroll a recording.
   One exclusive file holds policy and ownership together. An interrupted
   update or an unavailable ledger disables cleanup, never a directory sweep. */
#include "replay_retention.h"
#include "gameplay/missions/mission_slots.h"
#include "platform/stock.h"
#include <bcrypt.h>
int fc_stream_digest(FILE *,char [65]);

typedef struct {
    uint64_t id,bytes,modified;
    wchar_t file[64];
    char digest[65];
} owned_match;
typedef struct {
    char magic[8];
    uint64_t directory,id,ticket;
    uint32_t volume,limit,count,checksum;
    owned_match queue[100];
} retention_data;
typedef struct {
    replay_root root;
    HANDLE handle;
    retention_data data;
} retention;

static int retention_write(retention *s){
    retention_data *d=&s->data;
    d->checksum=0;
    d->checksum=fc_file_crc32(d,sizeof *d);
    DWORD written=0;
    return SetFilePointer(s->handle,0,NULL,FILE_BEGIN)==0 &&
           WriteFile(s->handle,d,sizeof *d,&written,NULL) && written==sizeof *d &&
           FlushFileBuffers(s->handle);
}
static void retention_release(retention *s){
    if(s->handle!=INVALID_HANDLE_VALUE)CloseHandle(s->handle);
    if(s->root.handle)CloseHandle(s->root.handle);
    free(s);
}

static retention *retention_open(int create,int *missing){
    if(missing)*missing=0;
    retention *s=calloc(1,sizeof *s);
    if(!s)return NULL;
    s->handle=INVALID_HANDLE_VALUE;
    if(!open_root(&s->root,0,create)){
        DWORD err=GetLastError();
        if(missing)*missing=(err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND);
        goto fail;
    }
    wcscpy(s->root.path+s->root.base,L"OpenFCEngine-retention.bin");
    int fresh=0;
    DWORD access=GENERIC_READ|GENERIC_WRITE;
    s->handle=CreateFileW(s->root.path,access,0,NULL,OPEN_EXISTING,
                          FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(s->handle==INVALID_HANDLE_VALUE && GetLastError()==ERROR_FILE_NOT_FOUND){
        if(!create){
            if(missing)*missing=1;
            goto fail;
        }
        s->handle=CreateFileW(s->root.path,access,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        fresh=1;
    }
    BY_HANDLE_FILE_INFORMATION info;
    if(s->handle==INVALID_HANDLE_VALUE || GetFileType(s->handle)!=FILE_TYPE_DISK ||
       !GetFileInformationByHandle(s->handle,&info) || info.nNumberOfLinks!=1 ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_READONLY)) ||
       !file_index(&info) || info.dwVolumeSerialNumber!=s->root.volume)goto fail;
    retention_data *d=&s->data;
    if(fresh){
        memcpy(d->magic,"FCRKEEP1",8);
        d->directory=s->root.id;
        d->volume=s->root.volume;
        d->id=file_index(&info);
    }else{
        DWORD bytes=0;
        if(join_words(info.nFileSizeHigh,info.nFileSizeLow)!=sizeof *d ||
           !ReadFile(s->handle,d,sizeof *d,&bytes,NULL) || bytes!=sizeof *d)goto fail;
        uint32_t checksum=d->checksum;
        d->checksum=0;
        if(checksum!=fc_file_crc32(d,sizeof *d) || memcmp(d->magic,"FCRKEEP1",8) ||
           d->directory!=s->root.id || d->volume!=s->root.volume || d->id!=file_index(&info) ||
           (d->limit!=0 && d->limit!=50 && d->limit!=100) || d->count>d->limit ||
           (!!d->limit!=!!d->ticket))goto fail;
    }
    return s;
fail:
    retention_release(s);
    return NULL;
}

unsigned fc_retention_limit(void){
    int missing;
    retention *s=retention_open(0,&missing);
    if(!s)return missing?0:FC_RETENTION_UNKNOWN;
    unsigned limit=s->data.limit;
    retention_release(s);
    return limit;
}
int fc_retention_set(unsigned limit){
    if(limit && limit!=50 && limit!=100)return 0;
    uint64_t ticket=0;
    if(limit && (BCryptGenRandom(NULL,(PUCHAR)&ticket,sizeof ticket,BCRYPT_USE_SYSTEM_PREFERRED_RNG) ||
                 !ticket))return 0;
    int missing;
    retention *s=retention_open(limit!=0,&missing);
    if(!s)return !limit && missing;
    int ok=1;
    if(limit!=s->data.limit){
        s->data.ticket=ticket;
        s->data.limit=limit;
        s->data.count=0;
        memset(s->data.queue,0,sizeof s->data.queue);
        ok=retention_write(s);
    }
    retention_release(s);
    return ok;
}

static void forget_match(retention_data *d,unsigned i){
    --d->count;
    memmove(d->queue+i,d->queue+i+1,(d->count-i)*sizeof *d->queue);
    memset(d->queue+d->count,0,sizeof *d->queue);
}
static int retention_index(const retention_data *d,const fc_replay_entry *e){
    if(e->directory_id!=d->directory || e->volume!=d->volume)return -1;
    for(unsigned i=0;i<d->count;i++){
        const owned_match *m=d->queue+i;
        if(m->id==e->file_id && m->bytes==e->size && m->modified==e->modified &&
           !wcsncmp(m->file,e->file,64))return (int)i;
    }
    return -1;
}
static int retention_find(const fc_replay_entry *e,int keep){
    if(!e || e->legacy || e->saved || e->status!=FC_REPLAY_READY)return 0;
    int missing;
    retention *s=retention_open(0,&missing);
    if(!s)return (missing || keep)?0:-1;
    int index=retention_index(&s->data,e);
    int found=index>=0;
    if(found && keep){
        forget_match(&s->data,(unsigned)index);
        found=retention_write(s);
    }
    retention_release(s);
    return found;
}
int fc_retention_tracked(const fc_replay_entry *e){return retention_find(e,0);}
int fc_retention_keep(const fc_replay_entry *e){return retention_find(e,1);}

uint64_t fc_retention_start(void){
    retention *s=retention_open(0,NULL);
    if(!s)return 0;
    uint64_t ticket=s->data.ticket;
    retention_release(s);
    return ticket;
}

/* This grammar is intentionally narrower than the browser's. No directory,
   legacy path, custom name, saved copy or alternate stream can qualify. */
static int match_filename(const wchar_t name[64]){
    if(!wmemchr(name,0,64) || wcsncmp(name,L"match-",6))return 0;
    const wchar_t *p=name+6;
    static const unsigned width[]={8,6,3,10,10};
    for(unsigned i=0;i<5;i++){
        size_t n=wcsspn(p,L"0123456789");
        if(!n || n>width[i] || (i<3 && n!=width[i]))return 0;
        p+=n;
        if(i<4 && *p++!='-')return 0;
    }
    return !wcscmp(p,L".fcr");
}

static int match_info(HANDLE h,DWORD volume,BY_HANDLE_FILE_INFORMATION *i){
    return GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,i) &&
           !(i->dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|
                                  FILE_ATTRIBUTE_READONLY)) &&
           i->dwVolumeSerialNumber==volume && i->nNumberOfLinks==1 && file_index(i);
}

/* Full source validation and stock digest precede enrollment. A retry or
   archive transition may be needed as part of a longer chain. Protect it. */
static int match_allowed(FILE *f){
    fc_replay_entry e={0};
    if(!fc_replay_read_header(f,&e) || e.custom || (e.mode && e.slot==FC_LAX_SLOT))return 0;
    const char *archive=fc_slot_file(e.mode,e.slot);
    if(!archive || strcmp(archive,e.archive))return 0;
    int stock=0;
    for(unsigned i=0;i<sizeof stock_files/sizeof *stock_files;i++)
        if(!strncmp(stock_files[i].path,"missions/",9) && !strcmp(stock_files[i].path+9,archive) &&
           !strcmp(stock_files[i].sha,e.sha)){stock=1;break;}
    if(!stock || !fc_replay_validate(f) || fseek(f,0,SEEK_SET))return 0;
    char row[REPLAY_LINE];
    int state=0;
    while(fgets(row,sizeof row,f)){
        const char *fields=record_fields(row);
        if(!fields)return 0;
        if(row[9]=='P')state=1;
        if(row[9]=='E' && (strstr(fields," kind=mark") || strstr(fields," kind=bookmark")))return 0;
        if(row[9]=='Z'){
            const char *end=strstr(fields," reason=");
            if(!state || !end)return 0;
            end+=8;
            return !strcmp(end,"leave") || !strcmp(end,"success") || !strcmp(end,"defeat") ||
                   !strcmp(end,"pa-win") || !strcmp(end,"pa-loss") || !strcmp(end,"frontend") ||
                   !strcmp(end,"window-close") || !strcmp(end,"window-close pause=1");
        }
    }
    return 0;
}

/* The browser uses the actual directory spelling for tracking. CreateFile
   can still resolve an old spelling after a case-only rename. Compare the
   long name while the exclusive handle prevents another rename. */
static int same_match_name(const wchar_t *path,const wchar_t *expected){
    WIN32_FIND_DATAW entry;
    HANDLE find=FindFirstFileW(path,&entry);
    if(find==INVALID_HANDLE_VALUE)return 0;
    FindClose(find);
    return !wcscmp(entry.cFileName,expected);
}

static int same_recording(HANDLE h,const fc_replay_entry *e){
    BY_HANDLE_FILE_INFORMATION info;
    return match_info(h,e->volume,&info) && file_index(&info)==e->file_id &&
           join_words(info.nFileSizeHigh,info.nFileSizeLow)==e->size &&
           file_time(info.ftLastWriteTime)==e->modified;
}

/* Manual deletion and automatic retirement have different eligibility
   rules. Both must recheck the exact name, identity and bytes, then delete
   only by the exclusive handle that passed those checks. */
static int remove_recording(replay_root *root,const fc_replay_entry *e,const char expected[65]){
    if(root->id!=e->directory_id || root->volume!=e->volume ||
       !replay_name(e->file) || e->size>REPLAY_BYTES)return 0;
    wcscpy(root->path+root->base,e->file);
    HANDLE h=CreateFileW(root->path,GENERIC_READ|DELETE,0,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return 0;
    FILE *f=binary_stream(h,0);
    if(!f)return 0;
    char digest[65];
    FILE_DISPOSITION_INFO remove={TRUE};
    int ok=same_recording(h,e) && same_match_name(root->path,e->file) &&
           fc_stream_digest(f,digest) && !memcmp(digest,expected,sizeof digest) &&
           same_recording(h,e) && SetFileInformationByHandle(h,FileDispositionInfo,&remove,sizeof remove);
    return !fclose(f) && ok;
}

/* The ledger has already durably forgotten this match. A busy or changed
   file is spared permanently. No broader browser names qualify here. */
static void retire_match(replay_root *root,const owned_match *m){
    if(!match_filename(m->file) || !m->bytes)return;
    fc_replay_entry e={.directory_id=root->id,.volume=root->volume,
        .file_id=m->id,.size=m->bytes,.modified=m->modified};
    wcscpy(e.file,m->file);
    remove_recording(root,&e,m->digest);
}

/* The details pin denies writers and deletion. Windows requires releasing
   it before opening for DELETE. Carry a digest across that gap and lock
   the cleanup queue only if this name could have been enrolled. */
int fc_replay_delete(const fc_replay_entry *e,FILE *pin){
    if(!pin)return FC_DELETE_FAILED;
    replay_root root;
    char digest[65];
    HANDLE h=(HANDLE)_get_osfhandle(_fileno(pin));
    if(!e || e->legacy>1 || e->size>REPLAY_BYTES || !replay_name(e->file) ||
       !same_recording(h,e) || fseek(pin,0,SEEK_SET) || !fc_stream_digest(pin,digest) ||
       !open_root(&root,e->legacy,0)){
        fclose(pin);
        return FC_DELETE_FAILED;
    }
    int missing=1,index=-1,result=FC_DELETE_FAILED;
    retention *s=NULL;
    if(!e->legacy && match_filename(e->file)){
        s=retention_open(0,&missing);
        if(s)index=retention_index(&s->data,e);
    }
    if(!fclose(pin) && (s || missing) &&
       (index<0 || !memcmp(s->data.queue[index].digest,digest,sizeof digest)) &&
       remove_recording(&root,e,digest)){
        result=FC_DELETE_DONE;
        if(index>=0){
            forget_match(&s->data,(unsigned)index);
            if(!retention_write(s))result=FC_DELETE_LEDGER_ERROR;
        }
    }
    if(s)retention_release(s);
    CloseHandle(root.handle);
    return result;
}

static void enroll(retention *s,const owned_match *m){
    retention_data *d=&s->data;
    for(unsigned i=0;i<d->count;i++)
        if(d->queue[i].id==m->id || !wcsncmp(d->queue[i].file,m->file,64))return;
    int full=d->count==d->limit;
    owned_match oldest=d->queue[0];
    if(full)forget_match(d,0);
    d->queue[d->count++]=*m;
    if(retention_write(s) && full)retire_match(&s->root,&oldest);
}

/* The writer's CREATE_NEW handle denies writes and deletion. Pin this
   exact file for inspection before closing the writer. Only its final
   timestamp depends on the close, which must also report success. */
int fc_retention_close(uint64_t ticket,FILE *writer,const char *path,unsigned bytes){
    static const char prefix[]="OpenFCEngine-replays/";
    if(!ticket || !bytes || bytes>REPLAY_BYTES || strncmp(path,prefix,sizeof prefix-1))
        return fclose(writer);
    const char *name=path+sizeof prefix-1;
    owned_match m={.bytes=bytes};
    if(strlen(name)>=64)return fclose(writer);
    for(unsigned i=0;name[i];i++)m.file[i]=(unsigned char)name[i];
    if(!match_filename(m.file))return fclose(writer);
    retention *s=retention_open(0,NULL);
    if(!s)return fclose(writer);
    FILE *pin=NULL;
    HANDLE w=(HANDLE)_get_osfhandle(_fileno(writer)),h=INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION original,info;
    int failed=fflush(writer);
    if(!failed && s->data.ticket==ticket && match_info(w,s->root.volume,&original) &&
       join_words(original.nFileSizeHigh,original.nFileSizeLow)==bytes){
        wcscpy(s->root.path+s->root.base,m.file);
        h=CreateFileW(s->root.path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                      NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        if(h!=INVALID_HANDLE_VALUE)pin=binary_stream(h,0);
    }
    int eligible=pin && match_info(h,s->root.volume,&info) &&
                 file_index(&info)==file_index(&original) && match_allowed(pin) &&
                 !fseek(pin,0,SEEK_SET) && fc_stream_digest(pin,m.digest);
    if(fclose(writer))failed=1;
    if(!failed && eligible && match_info(h,s->root.volume,&info)){
        m.id=file_index(&info);
        m.modified=file_time(info.ftLastWriteTime);
        enroll(s,&m);
    }
    if(pin)fclose(pin);
    retention_release(s);
    return failed?EOF:0;
}
