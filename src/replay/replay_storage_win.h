/* Included by replay_library.c. Own the pinned directory and exclusive
   Windows handles. The caller validates and updates the ledger bytes while
   the file is locked. No operation here enumerates candidates for removal. */
#include <bcrypt.h>
int fc_stream_digest(FILE *,char [65]);

typedef struct {
    uint64_t id,bytes,modified;
    wchar_t file[64];
    char digest[65];
    unsigned char reserved[7];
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
    int fresh;
    retention_data data;
} retention;

typedef struct {
    uint64_t directory,id;
    uint32_t volume;
    int missing,fresh;
} retention_identity;
_Static_assert(sizeof(owned_match)==224 && sizeof(retention_data)==22448 &&
               offsetof(retention_data,checksum)==44,"retention file layout");

int fc_store_retention(void *lock,const retention_data *d){
    retention *s=lock;
    DWORD written=0;
    if(SetFilePointer(s->handle,0,NULL,FILE_BEGIN)!=0 ||
       !WriteFile(s->handle,d,sizeof *d,&written,NULL) || written!=sizeof *d ||
       !FlushFileBuffers(s->handle))return 0;
    s->fresh=0;
    return 1;
}
void fc_unlock_retention(void *lock){
    retention *s=lock;
    /* Only the exclusive creator can discard an unfinished ledger. If
       disposition fails, leave it for the normal damaged-file checks. */
    if(s->fresh){
        FILE_DISPOSITION_INFO remove={TRUE};
        SetFileInformationByHandle(s->handle,FileDispositionInfo,&remove,sizeof remove);
    }
    if(s->handle!=INVALID_HANDLE_VALUE)CloseHandle(s->handle);
    if(s->root.handle)CloseHandle(s->root.handle);
    free(s);
}

void *fc_lock_retention(const char *folder,int create,retention_identity *observed,retention_data **data){
    *observed=(retention_identity){0};
    retention *s=calloc(1,sizeof *s);
    if(!s)return NULL;
    s->handle=INVALID_HANDLE_VALUE;
    if(!open_root(&s->root,folder,create)){
        DWORD err=GetLastError();
        observed->missing=(err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND);
        goto fail;
    }
    wcscpy(s->root.path+s->root.base,L"OpenFCEngine-retention.bin");
    DWORD access=GENERIC_READ|GENERIC_WRITE;
    s->handle=CreateFileW(s->root.path,access,0,NULL,OPEN_EXISTING,
                          FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(s->handle==INVALID_HANDLE_VALUE && GetLastError()==ERROR_FILE_NOT_FOUND){
        if(!create){
            observed->missing=1;
            goto fail;
        }
        s->handle=CreateFileW(s->root.path,access|DELETE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        /* A folder may allow writing a ledger without granting deletion. */
        if(s->handle==INVALID_HANDLE_VALUE && GetLastError()==ERROR_ACCESS_DENIED)
            s->handle=CreateFileW(s->root.path,access,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        s->fresh=s->handle!=INVALID_HANDLE_VALUE;
    }
    BY_HANDLE_FILE_INFORMATION info;
    if(s->handle==INVALID_HANDLE_VALUE || GetFileType(s->handle)!=FILE_TYPE_DISK ||
       !GetFileInformationByHandle(s->handle,&info) || info.nNumberOfLinks!=1 ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_READONLY)) ||
       !file_index(&info) || info.dwVolumeSerialNumber!=s->root.volume)goto fail;
    retention_data *d=&s->data;
    if(!s->fresh){
        DWORD bytes=0;
        if(join_words(info.nFileSizeHigh,info.nFileSizeLow)!=sizeof *d ||
           !ReadFile(s->handle,d,sizeof *d,&bytes,NULL) || bytes!=sizeof *d)goto fail;
    }
    observed->fresh=s->fresh;
    observed->directory=s->root.id;
    observed->volume=s->root.volume;
    observed->id=file_index(&info);
    *data=d;
    return s;
fail:
    fc_unlock_retention(s);
    return NULL;
}

uint64_t fc_new_retention_ticket(void){
    uint64_t value=0;
    return BCryptGenRandom(NULL,(PUCHAR)&value,sizeof value,BCRYPT_USE_SYSTEM_PREFERRED_RNG)?0:value;
}

static int match_info(HANDLE h,DWORD volume,BY_HANDLE_FILE_INFORMATION *i){
    return GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,i) &&
           !(i->dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|
                                  FILE_ATTRIBUTE_READONLY)) &&
           i->dwVolumeSerialNumber==volume && i->nNumberOfLinks==1 && file_index(i);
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

static int same_recording(HANDLE h,const fc_replay_file *e){
    BY_HANDLE_FILE_INFORMATION info;
    return match_info(h,e->volume,&info) && file_index(&info)==e->file_id &&
           join_words(info.nFileSizeHigh,info.nFileSizeLow)==e->size &&
           file_time(info.ftLastWriteTime)==e->modified;
}

/* Manual deletion and automatic retirement have different eligibility
   rules. Both must recheck the exact name, identity and bytes, then delete
   only by the exclusive handle that passed those checks. */
static int remove_recording(replay_root *root,const fc_replay_file *e,const char expected[65]){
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

/* The caller has persisted the replacement queue before this operation. */
void fc_retire_recording(void *lock,const fc_replay_file *entry,const char digest[65]){
    remove_recording(&((retention *)lock)->root,entry,digest);
}

/* Keep the browser's read pin and the directory open until the caller
   has checked ownership. On failure consume the read pin here. */
void *fc_prepare_removal(const char *folder,const fc_replay_file *e,FILE *pin,char digest[65]){
    if(!pin)return NULL;
    replay_root *root=malloc(sizeof *root);
    HANDLE h=(HANDLE)_get_osfhandle(_fileno(pin));
    if(!root || !e || e->legacy>1 || e->size>REPLAY_BYTES || !replay_name(e->file) ||
       !same_recording(h,e) || fseek(pin,0,SEEK_SET) || !fc_stream_digest(pin,digest) ||
       !open_root(root,folder,0)){
        fclose(pin);
        free(root);
        return NULL;
    }
    return root;
}

/* DELETE is incompatible with the read pin. Recheck the long name,
   file identity and digest across that gap. A NULL digest cancels. */
int fc_finish_removal(void *guard,FILE *pin,const fc_replay_file *e,const char *digest){
    replay_root *root=guard;
    int removed=!fclose(pin) && digest && remove_recording(root,e,digest);
    CloseHandle(root->handle);
    free(root);
    return removed;
}

/* The writer denies writes and deletion. Pin this exact file before
   closing it, then sample the final timestamp after a successful close. */
FILE *fc_pin_written_match(void *lock,FILE *writer,const owned_match *m){
    replay_root *root=&((retention *)lock)->root;
    HANDLE w=(HANDLE)_get_osfhandle(_fileno(writer));
    BY_HANDLE_FILE_INFORMATION original,info;
    if(!wmemchr(m->file,0,64) || !match_info(w,root->volume,&original) ||
       join_words(original.nFileSizeHigh,original.nFileSizeLow)!=m->bytes)return NULL;
    wcscpy(root->path+root->base,m->file);
    HANDLE h=CreateFileW(root->path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                          NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return NULL;
    FILE *pin=binary_stream(h,0);
    if(pin && (!match_info(h,root->volume,&info) || file_index(&info)!=file_index(&original))){
        fclose(pin);
        return NULL;
    }
    return pin;
}

int fc_final_match_identity(FILE *pin,uint32_t volume,owned_match *item){
    HANDLE h=(HANDLE)_get_osfhandle(_fileno(pin));
    BY_HANDLE_FILE_INFORMATION info;
    if(!match_info(h,volume,&info))return 0;
    item->id=file_index(&info);
    item->modified=file_time(info.ftLastWriteTime);
    return 1;
}
