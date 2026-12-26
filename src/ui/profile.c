/* Player profile storage. This intentionally does not use or
 * imitate the original save.cfg table or its write-on-load behavior.
 * All integers on disk are little endian; no compiler structs are serialized.
 * Record: magic[8], version:u32, kind:u32, payload_len:u32, slot:u32,
 * saved_utc:u64, crc32:u32, payload[68] = exactly 104 bytes. CRC covers the
 * entire record with its CRC field zero. Schema 1 admits the pinned PC EXE's
 * bounded frontend state, preserving all other progress bytes exactly. */
#if defined(__APPLE__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#elif !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "profile.h"
#include "platform/display_mode.h"
#include "resources/file_crc.h"
#include "gameplay/missions/progress_layout.h"
#include "gameplay/missions/mission_slots.h"
#include "rendering/opengl/appearance.h"
#include "rendering/opengl/texture_mode.h"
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

#define RECORD_BYTES 104u
#define PAYLOAD_AT 36u
#define STORE_TAG 0x50464331u
#define KIND_PROGRESS 1u
#define KIND_DISPLAY 2u
#define KIND_AUDIO 3u
#define KIND_RECORDING 4u
#define KIND_SCENE 5u
#define KIND_PRESENTATION 6u
#define KIND_WINDOW 7u
#define KIND_CONTROLLER 8u
#define KIND_UPSCALING 9u
#define KIND_DETAILS 10u
#define KIND_MIX 11u
#define KIND_VISUALS 12u
#define KIND_CAMERA 13u
static const uint8_t magic[8]={'O','F','C','P','R','E','V',0};

/* Compile-time-only fault seam used by the standalone synthetic tests. */
#ifdef FC_PROFILE_TESTING
extern int fc_profile_test_fault(const char *phase);
#define TEST_FAULT(phase) fc_profile_test_fault(phase)
#else
#define TEST_FAULT(phase) 0
#endif

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void wr32(uint8_t *p,uint32_t v) { for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(i*8)); }
static uint64_t rd64(const uint8_t *p) { return rd32(p) | (uint64_t)rd32(p+4)<<32; }
static void wr64(uint8_t *p,uint64_t v) { wr32(p,(uint32_t)v); wr32(p+4,(uint32_t)(v>>32)); }
static int valid_store(const fc_profile_store *s) {
    return s && s->initialized==STORE_TAG && s->directory[0] &&
           memchr(s->directory,0,sizeof s->directory)!=NULL;
}
static void filename(char name[32],unsigned slot) {
    if(slot) snprintf(name,32,"slot-%02u.fcp",slot);
    else memcpy(name,"display.fcp",12);
}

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
static fc_profile_status read_record(const fc_profile_store *s,const char *name,uint8_t out[RECORD_BYTES]) {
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
    if(size.QuadPart!=RECORD_BYTES) { status=FC_PROFILE_CORRUPT; goto done; }
    if(ReadFile(f,out,RECORD_BYTES,&got,NULL) && got==RECORD_BYTES) status=FC_PROFILE_OK;
done:
    if(!CloseHandle(f) && status==FC_PROFILE_OK) status=FC_PROFILE_IO;
    return status;
}
static fc_profile_status write_record(const fc_profile_store *s,const char *name,const uint8_t data[RECORD_BYTES],int overwrite,int *published) {
    fc_profile_status status=root_ready(s,1); if(status!=FC_PROFILE_OK) return status;
    wchar_t target[FC_PROFILE_PATH_BYTES],tmp[FC_PROFILE_PATH_BYTES];
    if(!path_of(s,name,target)) return FC_PROFILE_INVALID;
    DWORD a=GetFileAttributesW(target);
    if(a!=INVALID_FILE_ATTRIBUTES && (a&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))) return FC_PROFILE_INVALID;
    if(a!=INVALID_FILE_ATTRIBUTES && !overwrite) return FC_PROFILE_EXISTS;
    HANDLE f=INVALID_HANDLE_VALUE;
    static unsigned serial;
    for(unsigned tries=0;tries<64;tries++) {
        /* A temporary sibling must fit wherever the shortest published
           name (audio.fcp) fits. CREATE_NEW arbitrates collisions. */
        char temp[10];
        snprintf(temp,sizeof temp,".%08x",(unsigned)GetCurrentProcessId() ^ ++serial);
        if(!path_of(s,temp,tmp)) return FC_PROFILE_INVALID;
        f=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH,NULL);
        if(f!=INVALID_HANDLE_VALUE) break;
        if(GetLastError()!=ERROR_FILE_EXISTS && GetLastError()!=ERROR_ALREADY_EXISTS) return FC_PROFILE_IO;
    }
    if(f==INVALID_HANDLE_VALUE) return FC_PROFILE_IO;
    DWORD wrote=0; status=FC_PROFILE_IO;
    if(!WriteFile(f,data,RECORD_BYTES,&wrote,NULL) || wrote!=RECORD_BYTES || TEST_FAULT("after-write")) goto fail;
    if(!FlushFileBuffers(f) || TEST_FAULT("after-flush")) goto fail;
    if(!CloseHandle(f)) { f=INVALID_HANDLE_VALUE; goto fail; } f=INVALID_HANDLE_VALUE;
    if(TEST_FAULT("before-replace")) goto fail;
    if(!MoveFileExW(tmp,target,MOVEFILE_WRITE_THROUGH|(overwrite?MOVEFILE_REPLACE_EXISTING:0))) {
        DWORD e=GetLastError();
        if(!overwrite && (e==ERROR_FILE_EXISTS || e==ERROR_ALREADY_EXISTS)) status=FC_PROFILE_EXISTS;
        goto fail;
    }
    if(published)*published=1;
    if(TEST_FAULT("after-replace")) return FC_PROFILE_IO;
    return FC_PROFILE_OK;
fail:
    if(f!=INVALID_HANDLE_VALUE) CloseHandle(f);
    DeleteFileW(tmp);
    return status;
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
static fc_profile_status read_record(const fc_profile_store *s,const char *name,uint8_t out[RECORD_BYTES]) {
    fc_profile_status status=root_ready(s,0); if(status!=FC_PROFILE_OK) return status;
    int dir=directory_fd(s); if(dir<0) return FC_PROFILE_IO;
    int fd=openat(dir,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC); int error=errno; close(dir);
    if(fd<0) return error==ENOENT ? FC_PROFILE_EMPTY : error==ELOOP ? FC_PROFILE_INVALID : FC_PROFILE_IO;
    struct stat st; status=FC_PROFILE_IO;
    if(fstat(fd,&st)) goto done;
    if(!S_ISREG(st.st_mode)) { status=FC_PROFILE_INVALID; goto done; }
    if(st.st_size!=RECORD_BYTES) { status=FC_PROFILE_CORRUPT; goto done; }
    size_t off=0;
    while(off<RECORD_BYTES) { ssize_t n=read(fd,out+off,RECORD_BYTES-off); if(n<0 && errno==EINTR) continue; if(n<=0) goto done; off+=(size_t)n; }
    { uint8_t extra; ssize_t n; do n=read(fd,&extra,1); while(n<0 && errno==EINTR); if(n!=0) { status=n>0?FC_PROFILE_CORRUPT:FC_PROFILE_IO; goto done; } }
    status=FC_PROFILE_OK;
done:
    if(close(fd) && status==FC_PROFILE_OK) status=FC_PROFILE_IO;
    return status;
}
static fc_profile_status write_record(const fc_profile_store *s,const char *name,const uint8_t data[RECORD_BYTES],int overwrite,int *published) {
    fc_profile_status status=root_ready(s,1); if(status!=FC_PROFILE_OK) return status;
    int dir=directory_fd(s); if(dir<0) return FC_PROFILE_IO;
    struct stat st;
    if(!fstatat(dir,name,&st,AT_SYMLINK_NOFOLLOW)) {
        if(!S_ISREG(st.st_mode)) { close(dir); return FC_PROFILE_INVALID; }
        if(!overwrite) { close(dir); return FC_PROFILE_EXISTS; }
    } else if(errno!=ENOENT) { close(dir); return FC_PROFILE_IO; }
    char tmp[96]; int fd=-1; static unsigned serial;
    for(unsigned tries=0;tries<64;tries++) {
        snprintf(tmp,sizeof tmp,".%s.tmp-%lu-%u",name,(unsigned long)getpid(),++serial);
        fd=openat(dir,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if(fd>=0) break;
        if(errno!=EEXIST) { close(dir); return FC_PROFILE_IO; }
    }
    if(fd<0) { close(dir); return FC_PROFILE_IO; }
    status=FC_PROFILE_IO;
    size_t off=0;
    while(off<RECORD_BYTES) { ssize_t n=write(fd,data+off,RECORD_BYTES-off); if(n<0 && errno==EINTR) continue; if(n<=0) goto fail; off+=(size_t)n; }
    if(TEST_FAULT("after-write") || fsync(fd) || TEST_FAULT("after-flush")) goto fail;
    if(close(fd)) { fd=-1; goto fail; } fd=-1;
    if(TEST_FAULT("before-replace")) goto fail;
    if(overwrite) { if(renameat(dir,tmp,dir,name)) goto fail; }
    else if(linkat(dir,tmp,dir,name,0)) { if(errno==EEXIST) status=FC_PROFILE_EXISTS; goto fail; }
    if(published)*published=1;
    if(!overwrite && unlinkat(dir,tmp,0)) goto fail;
    /* If this late flush fails, the new complete record can already be visible.
     * It is never rolled back over a potentially newer successful writer. */
    status=TEST_FAULT("after-replace") || fsync(dir)!=0 ? FC_PROFILE_IO : FC_PROFILE_OK;
    close(dir); return status;
fail:
    if(fd>=0) close(fd);
    unlinkat(dir,tmp,0); close(dir); return status;
}
#endif

static fc_profile_status init_profile(fc_profile_store *store,const char *name,const char *legacy) {
    if(!store) return FC_PROFILE_INVALID;
    fc_profile_store value; memset(&value,0,sizeof value);
#ifdef _WIN32
    wchar_t wide[FC_PROFILE_PATH_BYTES]; DWORD n=GetModuleFileNameW(NULL,wide,FC_PROFILE_PATH_BYTES);
    if(!n || n>=FC_PROFILE_PATH_BYTES) return FC_PROFILE_IO;
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,-1,value.directory,sizeof value.directory,NULL,NULL)) return FC_PROFILE_IO;
    for(char *p=value.directory;*p;p++) if(*p=='\\') *p='/';
#elif defined(__APPLE__)
    char raw[FC_PROFILE_PATH_BYTES]; uint32_t n=sizeof raw;
    if(_NSGetExecutablePath(raw,&n) || !realpath(raw,value.directory)) return FC_PROFILE_IO;
#else
    ssize_t n=readlink("/proc/self/exe",value.directory,sizeof value.directory-1);
    if(n<=0 || (size_t)n>=sizeof value.directory-1) return FC_PROFILE_IO;
    value.directory[n]=0;
#endif
    char *slash=strrchr(value.directory,'/'); if(!slash) return FC_PROFILE_IO;
    size_t prefix=(size_t)(slash-value.directory)+1;
    if(strlen(name)>=sizeof value.directory-prefix) return FC_PROFILE_IO;
    strcpy(value.directory+prefix,name);
    value.initialized=STORE_TAG;
    fc_profile_status status=root_ready(&value,0);
    /* A new profile wins as a whole, even if a particular slot is empty.
       Mixing folders per file can bring back progress a player removed. */
    if(status==FC_PROFILE_EMPTY && strlen(legacy)<sizeof value.directory-prefix){
        strcpy(value.directory+prefix,legacy);
        status=root_ready(&value,0);
        if(status==FC_PROFILE_EMPTY)strcpy(value.directory+prefix,name);
    }
    if(status!=FC_PROFILE_OK && status!=FC_PROFILE_EMPTY) return status;
    *store=value; return FC_PROFILE_OK;
}
fc_profile_status fc_profile_init(fc_profile_store *store) {
    return init_profile(store,"OpenFCEngine-profile","OpenFC-preview-profile");
}
fc_profile_status fc_profile_init_development(fc_profile_store *store) {
    return init_profile(store,"OpenFCEngine-developer-profile","OpenFC-developer-profile");
}
int fc_profile_progress_supported(const uint8_t p[FC_PROFILE_PROGRESS_BYTES]) {
    _Static_assert(FC_PROFILE_PROGRESS_BYTES==FC_SAVE_BYTES,"profile extent");
    return fc_progress_indices_valid(p);
}
static void pack(uint8_t data[RECORD_BYTES],unsigned kind,unsigned slot,const uint8_t *payload,unsigned bytes) {
    memset(data,0,RECORD_BYTES); memcpy(data,magic,sizeof magic);
    wr32(data+8,1); wr32(data+12,kind); wr32(data+16,bytes); wr32(data+20,slot);
    time_t now=time(NULL); wr64(data+24,now<0?0:(uint64_t)now);
    memcpy(data+PAYLOAD_AT,payload,bytes); wr32(data+32,fc_file_crc32(data,RECORD_BYTES));
}
static fc_profile_status unpack(uint8_t data[RECORD_BYTES],unsigned kind,unsigned slot,unsigned bytes) {
    if(memcmp(data,magic,sizeof magic)) return FC_PROFILE_CORRUPT;
    uint32_t expected=rd32(data+32);
    wr32(data+32,0);
    uint32_t actual=fc_file_crc32(data,RECORD_BYTES);
    wr32(data+32,expected);
    if(expected!=actual) return FC_PROFILE_CORRUPT;
    if(rd32(data+8)!=1 || rd32(data+12)!=kind || rd32(data+16)!=bytes) return FC_PROFILE_UNSUPPORTED;
    if(rd32(data+20)!=slot || rd64(data+24)>253402300799ull) return FC_PROFILE_CORRUPT;
    return FC_PROFILE_OK;
}
static void label(fc_profile_data *out) {
    static const char *pa[]={"Slim","ConFt","hk","Ovmp","Mp","Joke"};
    time_t stamp=(time_t)out->saved_utc; struct tm utc; memset(&utc,0,sizeof utc);
#ifdef _WIN32
    int valid=gmtime_s(&utc,&stamp)==0;
#else
    int valid=gmtime_r(&stamp,&utc)!=NULL;
#endif
    char when[32]="UTC time unavailable";
    if(valid) strftime(when,sizeof when,"%Y-%m-%d %H:%M UTC",&utc);
    if(out->progress[FC_SAVE_MODE]) snprintf(out->label,sizeof out->label,"Slot %02u | Campaign %s | %s",out->slot,fc_cw_files[out->progress[FC_SAVE_CW]],when);
    else snprintf(out->label,sizeof out->label,"Slot %02u | PA %s L%u | %s",out->slot,pa[out->progress[FC_SAVE_PA]],out->progress[FC_SAVE_SELECTED+out->progress[FC_SAVE_PA]]+1u,when);
}
fc_profile_status fc_profile_load(const fc_profile_store *s,unsigned slot,fc_profile_data *out) {
    if(!valid_store(s) || !out || slot<1 || slot>FC_PROFILE_SLOTS) return FC_PROFILE_INVALID;
    char name[32]; filename(name,slot); uint8_t data[RECORD_BYTES];
    fc_profile_status status=read_record(s,name,data); if(status!=FC_PROFILE_OK) return status;
    status=unpack(data,KIND_PROGRESS,slot,FC_PROFILE_PROGRESS_BYTES); if(status!=FC_PROFILE_OK) return status;
    if(!fc_profile_progress_supported(data+PAYLOAD_AT)) return FC_PROFILE_UNSUPPORTED;
    fc_profile_data value; memset(&value,0,sizeof value); value.slot=slot; value.saved_utc=rd64(data+24);
    memcpy(value.progress,data+PAYLOAD_AT,sizeof value.progress); label(&value); *out=value; return FC_PROFILE_OK;
}
fc_profile_status fc_profile_save(const fc_profile_store *s,unsigned slot,const uint8_t p[FC_PROFILE_PROGRESS_BYTES],int overwrite) {
    if(!valid_store(s) || slot<1 || slot>FC_PROFILE_SLOTS || (overwrite!=0 && overwrite!=1)) return FC_PROFILE_INVALID;
    if(!fc_profile_progress_supported(p)) return FC_PROFILE_UNSUPPORTED;
    char name[32]; filename(name,slot); uint8_t data[RECORD_BYTES]; pack(data,KIND_PROGRESS,slot,p,FC_PROFILE_PROGRESS_BYTES);
    return write_record(s,name,data,overwrite,NULL);
}

typedef struct {
    const char *name;
    unsigned bit;
    int existed;
    uint8_t before[RECORD_BYTES],after[RECORD_BYTES];
} preference_file;
struct fc_pending_preferences {
    unsigned count;
    preference_file files[11];
};
static fc_profile_status write_preference(const fc_profile_store *s,const char *name,const uint8_t *data) {
    struct fc_pending_preferences *pending=s->pending;
    if(!pending)return write_record(s,name,data,1,NULL);
    if(pending->count>=sizeof pending->files/sizeof pending->files[0])return FC_PROFILE_INVALID;
    preference_file *file=&pending->files[pending->count];
    fc_profile_status status=read_record(s,name,file->before);
    if(status!=FC_PROFILE_OK && status!=FC_PROFILE_EMPTY)return status;
    file->name=name;
    file->bit=1u<<rd32(data+12); /* kind from pack(), never from disk */
    file->existed=status==FC_PROFILE_OK;
    memcpy(file->after,data,RECORD_BYTES);
    pending->count++;
    return FC_PROFILE_OK;
}

/* A reported failure may follow replacement. Only undo our exact record,
 * including its timestamp, and verify the outcome even if undo reports IO. */
static int restore_preference(const fc_profile_store *s,const preference_file *file) {
    uint8_t current[RECORD_BYTES];
    fc_profile_status status=read_record(s,file->name,current);
    if(status==FC_PROFILE_OK && !memcmp(current,file->after,RECORD_BYTES)){
        if(file->existed)write_record(s,file->name,file->before,1,NULL);
        else {
#ifdef _WIN32
            wchar_t path[FC_PROFILE_PATH_BYTES];
            if(path_of(s,file->name,path))DeleteFileW(path);
#else
            int dir=directory_fd(s);
            if(dir>=0){unlinkat(dir,file->name,0);fsync(dir);close(dir);}
#endif
        }
        status=read_record(s,file->name,current);
    }
    return file->existed ? status==FC_PROFILE_OK && !memcmp(current,file->before,RECORD_BYTES)
                         : status==FC_PROFILE_EMPTY;
}

void fc_profile_retry_preferences(const fc_profile_store *s,fc_profile_preferences *e) {
    if(s->unrecovered&(1u<<KIND_SCENE))e->save_scene=1;
    if(s->unrecovered&(1u<<KIND_RECORDING))e->save_recording=1;
    if(s->unrecovered&(1u<<KIND_AUDIO))e->save_audio=1;
    if(s->unrecovered&(1u<<KIND_CONTROLLER))e->save_controller=1;
    if(s->unrecovered&(1u<<KIND_PRESENTATION))e->save_presentation=1;
    if(s->unrecovered&(1u<<KIND_UPSCALING))e->save_upscaling=1;
    if(s->unrecovered&(1u<<KIND_DETAILS))e->save_details=1;
    if(s->unrecovered&(1u<<KIND_MIX))e->save_mix=1;
    if(s->unrecovered&(1u<<KIND_VISUALS))e->save_visuals=1;
    if(s->unrecovered&(1u<<KIND_CAMERA))e->save_camera=1;
    if(s->unrecovered&(1u<<KIND_DISPLAY))e->save_display=1;
}

fc_profile_status fc_profile_write_preferences(fc_profile_store *s,fc_profile_preferences e) {
    if(!valid_store(s) || s->pending)return FC_PROFILE_INVALID;
    struct fc_pending_preferences pending={0};
    fc_profile_store draft=*s;
    draft.pending=&pending;
    fc_profile_status status;
    if((e.save_scene && (status=fc_profile_scene(&draft,&e.height,&e.aspect,1))!=FC_PROFILE_OK) ||
       (e.save_recording && (status=fc_profile_recording(&draft,&e.record,1))!=FC_PROFILE_OK) ||
       (e.save_audio && (status=fc_profile_write_audio(&draft,e.effects,e.music))!=FC_PROFILE_OK) ||
       (e.save_controller && (status=fc_profile_controller(&draft,&e.direct,&e.layout,1))!=FC_PROFILE_OK) ||
       (e.save_presentation && (status=fc_profile_presentation(&draft,&e.look,&e.pad,1))!=FC_PROFILE_OK) ||
       (e.save_upscaling && (status=fc_profile_upscaling(&draft,&e.texture,1))!=FC_PROFILE_OK) ||
       (e.save_details && (status=fc_profile_details(&draft,&e.details,1))!=FC_PROFILE_OK) ||
       (e.save_mix && (status=fc_profile_mix(&draft,&e.speech,&e.limiter,1))!=FC_PROFILE_OK) ||
       (e.save_visuals && (status=fc_profile_visuals(&draft,&e.visuals,1))!=FC_PROFILE_OK) ||
       (e.save_camera && (status=fc_profile_camera(&draft,e.camera,1))!=FC_PROFILE_OK) ||
       (e.save_display && (status=fc_profile_write_display(&draft,e.mode,e.scale,e.bars))!=FC_PROFILE_OK))
        return status;
    unsigned changed=0;
    for(unsigned i=0;i<pending.count;i++){
        preference_file *file=&pending.files[i];
        int published=0;
        status=write_record(s,file->name,file->after,file->existed,&published);
        if(status==FC_PROFILE_OK){changed|=file->bit;continue;}
        /* A competing creator can have identical bytes. Never undo a
         * record which this attempt did not successfully install. */
        for(unsigned n=i+published;n>0;n--){
            preference_file *prior=&pending.files[n-1];
            if(!restore_preference(s,prior)){
                s->unrecovered|=prior->bit;
                status=FC_PROFILE_PARTIAL;
            }
        }
        return status;
    }
    s->unrecovered&=~changed;
    return FC_PROFILE_OK;
}

fc_profile_status fc_profile_write_display(const fc_profile_store *s,int mode,int scaling,int bars) {
    if(!valid_store(s) || mode<0 || mode>FC_BORDERLESS || scaling<0 || scaling>4 || bars<0 || bars>1) return FC_PROFILE_INVALID;
    uint8_t payload[3]={(uint8_t)mode,(uint8_t)scaling,(uint8_t)bars}, data[RECORD_BYTES];
    pack(data,KIND_DISPLAY,0,payload,sizeof payload); return write_preference(s,"display.fcp",data);
}
fc_profile_status fc_profile_read_display(const fc_profile_store *s,int *mode,int *scaling,int *bars) {
    if(!valid_store(s) || !mode || !scaling || !bars) return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES]; fc_profile_status status=read_record(s,"display.fcp",data); if(status!=FC_PROFILE_OK) return status;
    status=unpack(data,KIND_DISPLAY,0,3); if(status!=FC_PROFILE_OK) return status;
    if(data[PAYLOAD_AT]>FC_BORDERLESS || data[PAYLOAD_AT+1]>4 || data[PAYLOAD_AT+2]>1) return FC_PROFILE_UNSUPPORTED;
    for(unsigned i=PAYLOAD_AT+3;i<RECORD_BYTES;i++) if(data[i]) return FC_PROFILE_UNSUPPORTED;
    *mode=data[PAYLOAD_AT]; *scaling=data[PAYLOAD_AT+1]; *bars=data[PAYLOAD_AT+2]; return FC_PROFILE_OK;
}
static int valid_rect(const fc_window_rect *r){
    return r->x>=-131072 && r->x<=131072 && r->y>=-131072 && r->y<=131072 &&
        r->w>=320 && r->w<=32768 && r->h>=240 && r->h<=32768 &&
        r->requested_w>=640 && r->requested_w<=3840 && r->requested_h>=480 && r->requested_h<=2160;
}
fc_profile_status fc_profile_window(const fc_profile_store *s,fc_window_rect *rect,int save){
    if(!valid_store(s) || !rect)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES],payload[24];
    if(save){
        if(!valid_rect(rect))return FC_PROFILE_INVALID;
        wr32(payload,rect->x);wr32(payload+4,rect->y);
        wr32(payload+8,rect->w);wr32(payload+12,rect->h);
        wr32(payload+16,rect->requested_w);wr32(payload+20,rect->requested_h);
        pack(data,KIND_WINDOW,0,payload,sizeof payload);
        return write_record(s,"window.fcp",data,1,NULL);
    }
    fc_profile_status status=read_record(s,"window.fcp",data);
    if(status!=FC_PROFILE_OK)return status;
    status=unpack(data,KIND_WINDOW,0,sizeof payload);
    if(status!=FC_PROFILE_OK)return status;
    const uint8_t *p=data+PAYLOAD_AT;
    fc_window_rect value={(int32_t)rd32(p),(int32_t)rd32(p+4),(int32_t)rd32(p+8),
                          (int32_t)rd32(p+12),(int32_t)rd32(p+16),(int32_t)rd32(p+20)};
    if(!valid_rect(&value))return FC_PROFILE_UNSUPPORTED;
    for(unsigned i=PAYLOAD_AT+sizeof payload;i<RECORD_BYTES;i++)if(data[i])return FC_PROFILE_UNSUPPORTED;
    *rect=value;
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_write_audio(const fc_profile_store *s,int effects,int music) {
    if(!valid_store(s) || effects<0 || effects>127 || music<0 || music>127) return FC_PROFILE_INVALID;
    uint8_t payload[2]={(uint8_t)effects,(uint8_t)music},data[RECORD_BYTES];
    pack(data,KIND_AUDIO,0,payload,sizeof payload);
    return write_preference(s,"audio.fcp",data);
}
fc_profile_status fc_profile_read_audio(const fc_profile_store *s,int *effects,int *music) {
    if(!valid_store(s) || !effects || !music) return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    fc_profile_status status=read_record(s,"audio.fcp",data);
    if(status!=FC_PROFILE_OK) return status;
    status=unpack(data,KIND_AUDIO,0,2);
    if(status!=FC_PROFILE_OK) return status;
    if(data[PAYLOAD_AT]>127 || data[PAYLOAD_AT+1]>127) return FC_PROFILE_UNSUPPORTED;
    for(unsigned i=PAYLOAD_AT+2;i<RECORD_BYTES;i++) if(data[i]) return FC_PROFILE_UNSUPPORTED;
    *effects=data[PAYLOAD_AT]; *music=data[PAYLOAD_AT+1];
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_mix(const fc_profile_store *s,int *speech,int *limiter,int save) {
    if(!valid_store(s) || !speech || !limiter)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    if(save){
        if((unsigned)*speech>200 || (unsigned)*limiter>1)return FC_PROFILE_INVALID;
        uint8_t payload[2]={(uint8_t)*speech,(uint8_t)*limiter};
        pack(data,KIND_MIX,0,payload,sizeof payload);
        return write_preference(s,"mix.fcp",data);
    }
    fc_profile_status result=read_record(s,"mix.fcp",data);
    if(result!=FC_PROFILE_OK)return result;
    result=unpack(data,KIND_MIX,0,2);
    if(result!=FC_PROFILE_OK)return result;
    if(data[PAYLOAD_AT]>200 || data[PAYLOAD_AT+1]>1)return FC_PROFILE_UNSUPPORTED;
    for(unsigned i=PAYLOAD_AT+2;i<RECORD_BYTES;i++)if(data[i])return FC_PROFILE_UNSUPPORTED;
    *speech=data[PAYLOAD_AT];
    *limiter=data[PAYLOAD_AT+1];
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_recording(const fc_profile_store *s,int *policy,int save) {
    if(!valid_store(s) || !policy)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    if(save){
        if(*policy<FC_RECORD_OFF || *policy>FC_RECORD_ASK)return FC_PROFILE_INVALID;
        uint8_t value=(uint8_t)*policy;
        pack(data,KIND_RECORDING,0,&value,1);
        return write_preference(s,"recording.fcp",data);
    }
    fc_profile_status result=read_record(s,"recording.fcp",data);
    if(result!=FC_PROFILE_OK)return result;
    result=unpack(data,KIND_RECORDING,0,1);
    if(result!=FC_PROFILE_OK)return result;
    if(data[PAYLOAD_AT]>FC_RECORD_ASK)return FC_PROFILE_UNSUPPORTED;
    *policy=data[PAYLOAD_AT];
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_camera(const fc_profile_store *s,fc_camera_options players[2],int save){
    if(!valid_store(s) || !players)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES],payload[8];
    if(save){
        for(unsigned i=0;i<2;i++){
            fc_camera_options o=players[i];
            if(!fc_camera_valid(o))return FC_PROFILE_INVALID;
            uint8_t *p=payload+4*i;
            p[0]=o.start;p[1]=o.cycle;p[2]=o.allow_mission;p[3]=o.last;
        }
        pack(data,KIND_CAMERA,0,payload,sizeof payload);
        return write_preference(s,"camera.fcp",data);
    }
    fc_profile_status status=read_record(s,"camera.fcp",data);
    if(status!=FC_PROFILE_OK)return status;
    status=unpack(data,KIND_CAMERA,0,sizeof payload);
    if(status!=FC_PROFILE_OK)return status;
    for(unsigned i=PAYLOAD_AT+sizeof payload;i<RECORD_BYTES;i++)if(data[i])return FC_PROFILE_UNSUPPORTED;
    fc_camera_options loaded[2];
    for(unsigned i=0;i<2;i++){
        const uint8_t *p=data+PAYLOAD_AT+4*i;
        loaded[i]=(fc_camera_options){p[0],p[1],p[2],p[3]};
        if(!fc_camera_valid(loaded[i]))return FC_PROFILE_UNSUPPORTED;
    }
    memcpy(players,loaded,sizeof loaded);
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_controller(const fc_profile_store *s,int *direct,fc_pad_layout *layout,int save) {
    if(!valid_store(s) || !direct || !layout)return FC_PROFILE_INVALID;
    /* Retain the compact encodings when both sticks have their original
       roles. The extension includes both clicks and an explicit mask
       (possibly zero), followed by left and right gameplay roles. */
    enum { original_bytes=2+FC_PAD_L3, click_bytes=2+FC_PAD_CONTROLS,
           unbound_bytes=click_bytes+2, stick_bytes=unbound_bytes+2 };
    _Static_assert(FC_PAD_ACTIONS<=16,"controller mask needs more than two bytes");
    uint8_t data[RECORD_BYTES],payload[stick_bytes];
    if(save){
        if((*direct!=0 && *direct!=1) || !fc_pad_valid(layout))return FC_PROFILE_INVALID;
        unsigned mask=fc_pad_unbound_mask(layout);
        unsigned bytes=mask?unbound_bytes:fc_pad_report_chord(layout)?original_bytes:click_bytes;
        if(layout->left_stick!=FC_STICK_CLASSIC || layout->right_stick!=FC_STICK_OFF)bytes=stick_bytes;
        payload[0]=(uint8_t)*direct;
        payload[1]=layout->deadzone;
        memcpy(payload+2,layout->binding,FC_PAD_CONTROLS);
        payload[click_bytes]=(uint8_t)mask;
        payload[click_bytes+1]=(uint8_t)(mask>>8);
        payload[unbound_bytes]=layout->left_stick;
        payload[unbound_bytes+1]=layout->right_stick;
        pack(data,KIND_CONTROLLER,0,payload,bytes);
        return write_preference(s,"controller.fcp",data);
    }
    fc_profile_status status=read_record(s,"controller.fcp",data);
    if(status!=FC_PROFILE_OK)return status;
    /* Check the record CRC before dispatching on the payload length. */
    uint32_t bytes=rd32(data+16);
    status=unpack(data,KIND_CONTROLLER,0,bytes);
    if(status!=FC_PROFILE_OK)return status;
    if(bytes!=1 && bytes!=original_bytes && bytes!=click_bytes && bytes!=unbound_bytes && bytes!=stick_bytes)
        return FC_PROFILE_UNSUPPORTED;
    /* Method-only profiles get defaults. Older layouts must still
       contain every action, even with a valid checksum. */
    fc_pad_layout value={{0,1,2,3,4,5,6,7,8,9,FC_PAD_UNUSED,FC_PAD_UNUSED},25,FC_STICK_CLASSIC,FC_STICK_OFF};
    if(bytes>1){
        value.deadzone=data[PAYLOAD_AT+1];
        memcpy(value.binding,data+PAYLOAD_AT+2,bytes==original_bytes?FC_PAD_L3:FC_PAD_CONTROLS);
    }
    if(bytes==stick_bytes){
        value.left_stick=data[PAYLOAD_AT+unbound_bytes];
        value.right_stick=data[PAYLOAD_AT+unbound_bytes+1];
    }
    if(data[PAYLOAD_AT]>1 || !fc_pad_valid(&value))return FC_PROFILE_UNSUPPORTED;
    unsigned mask=0;
    if(bytes==unbound_bytes || bytes==stick_bytes){
        mask=data[PAYLOAD_AT+click_bytes] | ((unsigned)data[PAYLOAD_AT+click_bytes+1]<<8);
        if(!mask && bytes==unbound_bytes)return FC_PROFILE_UNSUPPORTED;
    }
    if(mask!=fc_pad_unbound_mask(&value))return FC_PROFILE_UNSUPPORTED;
    *direct=data[PAYLOAD_AT];
    *layout=value;
    return FC_PROFILE_OK;
}
fc_profile_status fc_profile_scene(const fc_profile_store *s,int *height,int *aspect,int save) {
    if(!valid_store(s) || !height || !aspect)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    if(save){
        if(!fc_display_valid(*height,*aspect))return FC_PROFILE_INVALID;
        uint8_t options[]={(uint8_t)*height,(uint8_t)*aspect};
        pack(data,KIND_SCENE,0,options,sizeof options);
        return write_preference(s,"scene.fcp",data);
    }
    fc_profile_status result=read_record(s,"scene.fcp",data);
    if(result!=FC_PROFILE_OK)return result;
    result=unpack(data,KIND_SCENE,0,2);
    if(result!=FC_PROFILE_OK)return result;
    if(!fc_display_valid(data[PAYLOAD_AT],data[PAYLOAD_AT+1]))return FC_PROFILE_UNSUPPORTED;
    *height=data[PAYLOAD_AT];*aspect=data[PAYLOAD_AT+1];
    return FC_PROFILE_OK;
}
const char *fc_profile_status_string(fc_profile_status status) {
    switch(status) {
    case FC_PROFILE_OK:return "OK";
    case FC_PROFILE_EMPTY:return "Empty slot / no saved preferences";
    case FC_PROFILE_CORRUPT:return "Corrupt or truncated profile file";
    case FC_PROFILE_UNSUPPORTED:return "Unsupported profile format or progress values";
    case FC_PROFILE_IO:return "Profile I/O failed";
    case FC_PROFILE_INVALID:return "Invalid argument or unsafe profile path";
    case FC_PROFILE_EXISTS:return "Slot already exists; confirm overwrite";
    case FC_PROFILE_PARTIAL:return "Could not restore all previous preferences";
    default:return "Unknown profile status";
    }
}

fc_profile_status fc_profile_presentation(const fc_profile_store *s,int *look,int *pad,int save) {
    if(!valid_store(s) || !look || !pad)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    if(save) {
        if((*look & ~FC_LOOK_ALL) || (*pad & ~1))return FC_PROFILE_INVALID;
        uint8_t payload[]={(uint8_t)*look,(uint8_t)*pad};
        pack(data,KIND_PRESENTATION,0,payload,sizeof payload);
        return write_preference(s,"presentation.fcp",data);
    }
    fc_profile_status status=read_record(s,"presentation.fcp",data);
    if(status!=FC_PROFILE_OK)return status;
    status=unpack(data,KIND_PRESENTATION,0,2);
    if(status!=FC_PROFILE_OK)return status;
    if((data[PAYLOAD_AT]&~FC_LOOK_ALL)||data[PAYLOAD_AT+1]>1)return FC_PROFILE_UNSUPPORTED;
    *look=data[PAYLOAD_AT];
    *pad=data[PAYLOAD_AT+1];
    return FC_PROFILE_OK;
}

fc_profile_status fc_profile_upscaling(const fc_profile_store *s,int *texture,int save) {
    if(!valid_store(s) || !texture)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    if(save){
        if(!fc_texture_user_mode(*texture))return FC_PROFILE_INVALID;
        uint8_t mode=(uint8_t)*texture;
        pack(data,KIND_UPSCALING,0,&mode,1);
        return write_preference(s,"upscaling.fcp",data);
    }
    fc_profile_status status=read_record(s,"upscaling.fcp",data);
    if(status!=FC_PROFILE_OK)return status;
    status=unpack(data,KIND_UPSCALING,0,1);
    if(status!=FC_PROFILE_OK)return status;
    /* A retired 4x trial used ID 5. Reading it leaves the file alone. */
    int mode=data[PAYLOAD_AT]==5?FC_TEXTURE_4X:data[PAYLOAD_AT];
    if(!fc_texture_user_mode(mode))return FC_PROFILE_UNSUPPORTED;
    for(unsigned i=PAYLOAD_AT+1;i<RECORD_BYTES;i++)if(data[i])return FC_PROFILE_UNSUPPORTED;
    *texture=mode;
    return FC_PROFILE_OK;
}

fc_profile_status fc_profile_details(const fc_profile_store *s,int *details,int save) {
    /* Keep the original one-byte format and use its free high bit. */
    _Static_assert((FC_LOOK_GLOW>>5)==0x20 && (FC_LOOK_DYNAMIC>>5)==0x80,"lighting record layout");
    if(!valid_store(s) || !details)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    if(save){
        if(*details & ~FC_LOOK_DETAIL_MASK)return FC_PROFILE_INVALID;
        uint8_t bits=(uint8_t)(*details>>5);
        pack(data,KIND_DETAILS,0,&bits,1);
        return write_preference(s,"details.fcp",data);
    }
    fc_profile_status status=read_record(s,"details.fcp",data);
    if(status!=FC_PROFILE_OK)return status;
    status=unpack(data,KIND_DETAILS,0,1);
    if(status!=FC_PROFILE_OK)return status;
    for(unsigned i=PAYLOAD_AT+1;i<RECORD_BYTES;i++)if(data[i])return FC_PROFILE_UNSUPPORTED;
    /* Older builds stored six flags plus a bypass for a non-empty group.
       Keep active glows only. New lighting records never use retired bits. */
    enum { legacy_bypass=2048 };
    int flags=data[PAYLOAD_AT]<<5;
    if(flags&FC_LOOK_DYNAMIC){
        if(flags & ~FC_LOOK_DETAIL_MASK)return FC_PROFILE_UNSUPPORTED;
    }else if(flags&legacy_bypass){
        if(flags==legacy_bypass)return FC_PROFILE_UNSUPPORTED;
        flags=0;
    }
    *details=fc_look_details(flags);
    return FC_PROFILE_OK;
}

/* Keep the one-byte lighting record readable by older players. A new
   install and an existing profile without this record both opt out. */
fc_profile_status fc_profile_visuals(const fc_profile_store *s,int *visuals,int save){
    if(!valid_store(s) || !visuals)return FC_PROFILE_INVALID;
    uint8_t data[RECORD_BYTES];
    if(save){
        if(!fc_valid_visuals((uint32_t)*visuals))return FC_PROFILE_INVALID;
        uint8_t payload[4];
        wr32(payload,(uint32_t)*visuals);
        pack(data,KIND_VISUALS,0,payload,sizeof payload);
        return write_preference(s,"visuals.fcp",data);
    }
    fc_profile_status status=read_record(s,"visuals.fcp",data);
    if(status!=FC_PROFILE_OK)return status;
    status=unpack(data,KIND_VISUALS,0,4);
    if(status!=FC_PROFILE_OK)return status;
    for(unsigned i=PAYLOAD_AT+4;i<RECORD_BYTES;i++)if(data[i])return FC_PROFILE_UNSUPPORTED;
    /* Retired water glints occupied bit 16. Accept checksummed records
       from that preview without changing their other choices. */
    uint32_t flags=rd32(data+PAYLOAD_AT)&~UINT32_C(0x10000);
    if(!fc_valid_visuals(flags))return FC_PROFILE_UNSUPPORTED;
    *visuals=(int)flags;
    return FC_PROFILE_OK;
}
