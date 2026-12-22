/* Read-only PC mission catalogue. Only the local picker supplies a path.
   Recordings select by content, including when a file has been renamed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <fcntl.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <SDL3_ttf/SDL_ttf.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif
#include "custom.h"
#include "custom_validate.h"
#include "gameplay/missions/mission_slots.h"

int fc_stream_digest(FILE *,char [65]);
int fc_file_identity(const char *,char [65]);

enum { MAP_NAME_CAP=260 };
typedef struct {
    wchar_t file[MAP_NAME_CAP];
    char label[MAP_NAME_CAP];
#ifdef _WIN32
    ULONGLONG size;
    FILETIME updated;
#else
    char utf8[PATH_MAX];
    off_t size;
    struct timespec updated;
    ino_t inode;
    dev_t device;
#endif
    int selection_checked;
    char selected_sha[65];
} entry;
static entry *maps;
static int count,choice=-1,active,bound=-1;
static wchar_t preferred[MAP_NAME_CAP];
#ifdef _WIN32
static WCHAR folder[MAX_PATH];
#endif
static const char *status;
static FILE *pinned;
static char digest[65];

int fc_custom_active(void){return active;}
int fc_custom_count(void){return count;}
int fc_custom_index(void){return choice;}
const char *fc_custom_status(void){return status;}
const char *fc_custom_name(int i){return i>=0 && i<count?maps[i].label:NULL;}
const wchar_t *fc_custom_filename(int i){return i>=0 && i<count?maps[i].file:NULL;}

static int compare(const void *left,const void *right){
    const entry *a=left,*b=right;
#ifdef _WIN32
    return CompareStringOrdinal(a->file,-1,b->file,-1,TRUE)-CSTR_EQUAL;
#else
    return strcasecmp(a->utf8,b->utf8);
#endif
}
static int preferred_name(const entry *e){
#ifdef _WIN32
    return CompareStringOrdinal(preferred,-1,e->file,-1,TRUE)==CSTR_EQUAL;
#else
    return !wcscmp(preferred,e->file);
#endif
}
static void display_name(entry *e){
    /* Match the uppercase, squared PC labels. Retain the exact wide name
       separately for file access, so spaces and dotted versions survive. */
    int j=0;
    for(const wchar_t *p=e->file;*p;p++){
        wchar_t c=*p;
        if(c>=L'a' && c<=L'z')c-=L'a'-L'A';
        if(c>=0xdc00 && c<=0xdfff && p>e->file && p[-1]>=0xd800 && p[-1]<=0xdbff)continue;
        e->label[j++]=c>=32 && c<127?(char)c:'?';
    }
    e->label[j]=0;
}

/* Keep one bounded list for the picker and replay resolution. */
static const char *reserve_entry(int *capacity){
    if(count<*capacity)return NULL;
    if(*capacity>=32768)return "TOO MANY FILES IN FOLDER.";
    int size=*capacity?2*(*capacity):16;
    entry *next=realloc(maps,size*sizeof *maps);
    if(!next)return "CANNOT ALLOCATE MAP LIST.";
    *capacity=size;
    maps=next;
    return NULL;
}

#ifdef _WIN32
/* Preserve names outside the stroke font using the Windows text renderer
   already on the host. The menu caches one tinted mask per visible row.
   A missing font or failed GDI allocation leaves the normal label usable. */
int fc_custom_mask(int i,int width,int height,uint32_t *pixels){
    if(!fc_custom_filename(i) || width<1 || height<1 || !pixels)return 0;
    BITMAPINFO b={0};
    b.bmiHeader=(BITMAPINFOHEADER){.biSize=sizeof(BITMAPINFOHEADER),.biWidth=width,
        .biHeight=-height,.biPlanes=1,.biBitCount=32,.biCompression=BI_RGB};
    HDC dc=CreateCompatibleDC(NULL);
    if(!dc)return 0;
    void *bits=NULL;
    HBITMAP image=CreateDIBSection(dc,&b,DIB_RGB_COLORS,&bits,NULL,0);
    HFONT font=CreateFontW(-height*4/5,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    int ok=0;
    if(image && bits && font){
        HGDIOBJ prev=SelectObject(dc,image),face=SelectObject(dc,font);
        RECT area={0,0,width,height};
        memset(bits,0,(size_t)width*height*4);
        SetBkColor(dc,RGB(0,0,0));
        SetTextColor(dc,RGB(255,255,255));
        if(prev && face && DrawTextW(dc,maps[i].file,-1,&area,
           DT_NOPREFIX|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS)){
            GdiFlush();
            for(size_t p=0;p<(size_t)width*height;p++){
                uint32_t alpha=((uint32_t *)bits)[p]&255;
                pixels[p]=(alpha<<24)|0xffffffu;
                if(alpha)ok=1;
            }
        }
        if(prev)SelectObject(dc,prev);
        if(face)SelectObject(dc,face);
    }
    if(font)DeleteObject(font);
    if(image)DeleteObject(image);
    DeleteDC(dc);
    return ok;
}

static const char *open_folder(void){
    static const WCHAR *const parts[]={L"mods",L"custom_missions"};
    folder[0]=0;
    for(unsigned i=0;i<2;i++){
        size_t at=wcslen(folder);
        wcscpy(folder+at,L"*");
        WIN32_FIND_DATAW row;
        HANDLE dir=FindFirstFileW(folder,&row);
        if(dir==INVALID_HANDLE_VALUE)return "CANNOT READ MAP FOLDER.";
        int matches=0;
        DWORD attr=0;
        do {
            if(CompareStringOrdinal(row.cFileName,-1,parts[i],-1,TRUE)!=CSTR_EQUAL)continue;
            matches++;
            wcscpy(folder+at,row.cFileName);
            attr=row.dwFileAttributes;
        }while(FindNextFileW(dir,&row));
        DWORD err=GetLastError();
        FindClose(dir);
        if(err!=ERROR_NO_MORE_FILES)return "CANNOT READ MAP FOLDER.";
        if(!matches)return "NO CUSTOM MISSIONS YET.";
        if(matches!=1)return "DUPLICATE MAP FOLDERS.";
        if(!(attr&FILE_ATTRIBUTE_DIRECTORY) || (attr&FILE_ATTRIBUTE_REPARSE_POINT))
            return "USE A REGULAR MAP FOLDER.";
        wcscat(folder,L"\\");
    }
    return NULL;
}
static int read_map(const entry *e){
    WCHAR path[MAX_PATH];
    if(wcslen(folder)+wcslen(e->file)>=MAX_PATH)return -1;
    wcscpy(path,folder);
    wcscat(path,e->file);
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return -1;
    BY_HANDLE_FILE_INFORMATION info;
    int fd=-1;
    if(GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,&info) &&
       !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) &&
       (((ULONGLONG)info.nFileSizeHigh<<32)|info.nFileSizeLow)==e->size &&
       !CompareFileTime(&info.ftLastWriteTime,&e->updated))
        fd=_open_osfhandle((intptr_t)h,_O_RDONLY|_O_BINARY|_O_NOINHERIT);
    if(fd<0)CloseHandle(h);
    return fd;
}
static FILE *stream(const entry *e){
    int fd=read_map(e);
    if(fd<0)return NULL;
    FILE *f=_fdopen(fd,"rb");
    if(!f)_close(fd);
    return f;
}
static const char *collect_files(void){
    const char *problem=open_folder();
    if(problem)return problem;
    WCHAR pattern[MAX_PATH];
    wcscpy(pattern,folder);
    wcscat(pattern,L"*");
    WIN32_FIND_DATAW row;
    HANDLE dir=FindFirstFileW(pattern,&row);
    if(dir==INVALID_HANDLE_VALUE)return "CANNOT READ MAP FOLDER.";
    int capacity=0;
    do {
        if(row.cFileName[0]==L'.' || (row.dwFileAttributes&
           (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT)))continue;
        problem=reserve_entry(&capacity);
        if(problem)break;
        entry *e=&maps[count++];
        *e=(entry){0};
        wcscpy(e->file,row.cFileName);
        e->size=((ULONGLONG)row.nFileSizeHigh<<32)|row.nFileSizeLow;
        e->updated=row.ftLastWriteTime;
    }while(FindNextFileW(dir,&row));
    DWORD err=GetLastError();
    FindClose(dir);
    if(problem || err!=ERROR_NO_MORE_FILES){
        count=0;
        return problem?problem:"CANNOT READ MAP FOLDER.";
    }
    return NULL;
}
#else
static struct timespec map_modified(const struct stat *st){
#ifdef __APPLE__
    return st->st_mtimespec;
#else
    return st->st_mtim;
#endif
}
/* Use the SDL font backend for names outside the stroke font. */
int fc_custom_mask(int i,int w,int h,uint32_t *pixels){
    if(!fc_custom_filename(i) || w<1 || h<1 || !pixels || (!TTF_WasInit() && !TTF_Init()))return 0;
#ifdef __APPLE__
    TTF_Font *font=TTF_OpenFont("/System/Library/Fonts/Supplemental/Arial Unicode.ttf",h*4/5);
    if(!font)font=TTF_OpenFont("/System/Library/Fonts/Supplemental/Arial.ttf",h*4/5);
    if(!font)font=TTF_OpenFont("/System/Library/Fonts/Helvetica.ttc",h*4/5);
#else
    TTF_Font *font=TTF_OpenFont("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",h*4/5);
#endif
    if(!font)return 0;
    SDL_Surface *text=TTF_RenderText_Blended(font,maps[i].utf8,0,(SDL_Color){255,255,255,255});
    TTF_CloseFont(font);
    if(!text)return 0;
    SDL_Surface *canvas=SDL_CreateSurfaceFrom(w,h,SDL_PIXELFORMAT_ARGB8888,pixels,w*4);
    int ok=0;
    if(canvas){
        SDL_Rect rect={0,(h-text->h)/2,text->w,text->h};
        SDL_FillSurfaceRect(canvas,NULL,0);
        SDL_SetSurfaceBlendMode(text,SDL_BLENDMODE_NONE);
        ok=SDL_BlitSurface(text,NULL,canvas,&rect);
        SDL_DestroySurface(canvas);
    }
    SDL_DestroySurface(text);
    return ok;
}
static int map_dir(void){
    int mods=open("mods",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(mods<0)return -1;
    int dir=openat(mods,"custom_missions",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    int err=errno;
    close(mods);
    errno=err;
    return dir;
}
static int read_map(const entry *e){
    int dir=map_dir();
    if(dir<0)return -1;
    int fd=openat(dir,e->utf8,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    close(dir);
    if(fd<0)return -1;
    struct stat st;
    if(!fstat(fd,&st) && S_ISREG(st.st_mode) && e->size==st.st_size &&
       e->device==st.st_dev && e->inode==st.st_ino){
        struct timespec updated=map_modified(&st);
        if(e->updated.tv_sec==updated.tv_sec && e->updated.tv_nsec==updated.tv_nsec)return fd;
    }
    close(fd);
    return -1;
}
static FILE *stream(const entry *e){
    int fd=read_map(e);
    if(fd<0)return NULL;
    FILE *f=fdopen(fd,"rb");
    if(!f)close(fd);
    return f;
}
static const char *collect_files(void){
    const char *problem=NULL;
    int fd=map_dir();
    if(fd<0)return errno==ENOENT?"NO CUSTOM MISSIONS YET.":"CANNOT READ MAP FOLDER.";
    DIR *dir=fdopendir(fd);
    if(!dir){close(fd);return "CANNOT READ MAP FOLDER.";}
    int capacity=0;
    for(;;){
        errno=0;
        struct dirent *row=readdir(dir);
        if(!row){if(errno)problem="CANNOT READ MAP FOLDER.";break;}
        struct stat st;
        if(row->d_name[0]=='.' || fstatat(fd,row->d_name,&st,AT_SYMLINK_NOFOLLOW) ||
           !S_ISREG(st.st_mode))continue;
        problem=reserve_entry(&capacity);
        if(problem)break;
        entry *e=&maps[count];
        *e=(entry){.size=st.st_size,.device=st.st_dev,.inode=st.st_ino,.updated=map_modified(&st)};
        if(strlen(row->d_name)>=sizeof e->utf8 || mbstowcs(e->file,row->d_name,MAP_NAME_CAP)>=MAP_NAME_CAP)continue;
        strcpy(e->utf8,row->d_name);
        count++;
    }
    closedir(dir);
    if(problem){count=0;return problem;}
    return NULL;
}
#endif

void fc_custom_select(int i){
    if(i<0 || i>=count || (pinned && i!=bound))return;
    choice=i;
    entry *e=&maps[i];
    wcscpy(preferred,e->file);
    /* A replacement can keep the same size and write time. Remember each
       row on first selection until Refresh, even if the player leaves
       the row and comes back. A failed read also waits for Refresh.
       Replays supply their own digest and do not need a picker snapshot. */
    if(active && !pinned && !e->selection_checked){
        e->selection_checked=1;
        FILE *f=stream(e);
        if(!f || !fc_stream_digest(f,e->selected_sha))e->selected_sha[0]=0;
        if(f)fclose(f);
    }
    fprintf(stderr,"custom selection=%d count=%d\n",i+1,count);
}
static const char *collect(void){
    const char *problem=collect_files();
    if(problem)return problem;
    if(!count)return "NO CUSTOM MISSIONS YET.";
    qsort(maps,count,sizeof *maps,compare);
    int valid=0,skipped=0;
    for(int i=0;i<count;){
        int next=i+1;
        while(next<count && !compare(&maps[i],&maps[next]))next++;
        entry *e=&maps[i];
        const char *why=NULL;
        if(next!=i+1)why="DUPLICATE MAP NAMES.";
        else {
            FILE *f=stream(e);
            why=f?fc_custom_problem(f):"CANNOT OPEN MAP FILE.";
            if(f)fclose(f);
        }
        if(!why){
            display_name(e);
            if(preferred_name(e))choice=valid;
            if(valid!=i)maps[valid]=*e;
            valid++;
        }else{
            skipped+=next-i;
            if(!problem || !strcmp(problem,"EXPECTED A COMPILED PC MISSION."))problem=why;
            fprintf(stderr,"custom skipped=%d reason=%s\n",next-i,why);
        }
        i=next;
    }
    count=valid;
    if(!count)return problem;
    if(skipped)return "SOME FILES SKIPPED.";
    return NULL;
}
void fc_custom_scan(void){
    if(pinned)return;
    free(maps);
    maps=NULL;
    count=0;
    choice=-1;
    status=collect();
    fprintf(stderr,"custom catalogue maps=%d status=%s\n",count,status?status:"ok");
    if(count)fc_custom_select(choice<0?0:choice);
}
void fc_custom_enter(void){
    active=1;
    fc_custom_scan();
}
void fc_custom_release(void){
    if(pinned)fclose(pinned);
    pinned=NULL;
    bound=-1;
    digest[0]=0;
}
void fc_custom_leave(void){
    fc_custom_release();
    active=0;
    free(maps);
    maps=NULL;
    count=0;
    choice=-1;
    status=NULL;
}
/* A recording supplies its own identity. The picker supplies a snapshot
   taken when the player first selected this row. */
static const char *pin(int i,const char *recorded_sha){
    FILE *f=stream(&maps[i]);
    if(!f)return "FILE CHANGED OR UNREADABLE.";
    const char *expected=recorded_sha?recorded_sha:maps[i].selected_sha;
    /* Preserve picker diagnostics. A replay may try every item in the
       catalog, so only parse the matching mission again on the held file. */
    const char *problem=recorded_sha?NULL:fc_custom_problem(f);
    if(!problem && !fc_stream_digest(f,digest))
        problem="CANNOT READ MAP FILE.";
    if(!problem && strcmp(digest,expected))problem="FILE CHANGED OR UNREADABLE.";
    if(!problem && recorded_sha)
        problem=fseek(f,0,SEEK_SET)?"CANNOT READ MAP FILE.":fc_custom_problem(f);
    if(problem){fclose(f);return problem;}
    /* Keep this read share until the menu returns. Every guest open gets
       an independent file position, including automatic scoreboard reloads. */
    pinned=f;
    bound=i;
    fprintf(stderr,"custom bound slot=%d selection=%d sha256=%s\n",FC_CUSTOM_SLOT,i+1,digest);
    return NULL;
}
const char *fc_custom_prepare(void){
    if(pinned)return NULL;
    if(choice<0 || choice>=count)return "SELECT A VALID PC PA MAP.";
    if(!maps[choice].selected_sha[0])return "FILE CHANGED OR UNREADABLE.";
#ifdef _WIN32
    const char *problem=open_folder();
    if(problem)return problem;
#endif
    return pin(choice,NULL);
}
const char *fc_custom_digest(const char *archive){
    return pinned && archive && !strcmp(archive,fc_pa_files[FC_CUSTOM_SLOT])?digest:NULL;
}
int fc_custom_open(void){
    if(!pinned || bound<0 || bound>=count)return -1;
    int fd=read_map(&maps[bound]);
    if(fd<0)return -1;
#ifdef _WIN32
    BY_HANDLE_FILE_INFORMATION a,b;
    if(GetFileInformationByHandle((HANDLE)_get_osfhandle(_fileno(pinned)),&a) &&
       GetFileInformationByHandle((HANDLE)_get_osfhandle(fd),&b) &&
       a.dwVolumeSerialNumber==b.dwVolumeSerialNumber &&
       a.nFileIndexHigh==b.nFileIndexHigh && a.nFileIndexLow==b.nFileIndexLow)return fd;
    _close(fd);
#else
    struct stat a,b;
    if(!fstat(fileno(pinned),&a) && !fstat(fd,&b) &&
       a.st_dev==b.st_dev && a.st_ino==b.st_ino)return fd;
    close(fd);
#endif
    return -1;
}
/* Resolve a label only when the player opens a recording. The same map
   bytes can live under a different name. Never change the current choice
   or the pinned mission just to show a title in the browser. */
uint32_t fc_custom_find_name(const char *sha,char *out,size_t cap){
    if(!cap)return 0;
    *out=0;
    uint32_t length=0;
    int temporary=!maps && !active && !pinned,previous=choice;
    if(temporary)collect();
    for(int i=0;i<count && !*out;++i){
        char hash[65];
        FILE *file=stream(maps+i);
        if(!file)continue;
        if(fc_stream_digest(file,hash) && !strcmp(sha,hash)){
            snprintf(out,cap,"%s",maps[i].label);
            length=(uint32_t)maps[i].size; /* Validated maps fit a signed 32-bit file offset. */
        }
        fclose(file);
    }
    if(temporary){free(maps);maps=NULL;count=0;choice=previous;}
    return length;
}

/* The browser already read a matching file to display its name. Try that
   length first, preserving catalog order among copies. A stale hint may
   only reorder attempts. Always compare the full digest on the held file. */
static int find_replay_map(const char *sha,uint32_t size_hint,int retry){
    for(int i=0;i<count;i++){
        int different_size=size_hint && maps[i].size!=size_hint;
        if(different_size!=retry)continue;
        if(!pin(i,sha))return i;
    }
    return -1;
}

int fc_custom_replay(const char *archive,const char *sha,int tagged,uint32_t size_hint){
    if(strcmp(archive,fc_pa_files[FC_CUSTOM_SLOT]))return !tagged;
    if(!tagged){
        /* Old in-place recordings have no picker tag. Prefer their original
           slot and try the picker only if it cannot supply those bytes. */
        char current[65];
        if(fc_file_identity("missions/Mp",current) && !strcmp(current,sha))return 1;
    }
    fc_custom_scan();
    int i=find_replay_map(sha,size_hint,0);
    if(i<0 && size_hint)i=find_replay_map(sha,size_hint,1);
    if(i>=0){
        fc_custom_select(i);
        active=tagged;
        fprintf(stderr,"custom replay tagged=%d matched=%s\n",tagged,sha);
        return 1;
    }
    fprintf(stderr,"replay archive mismatch %s expected=%s in mods/custom_missions\n",archive,sha);
    return 0;
}
