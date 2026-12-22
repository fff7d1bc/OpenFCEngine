/* Read-only PC mission catalogue. Only the local picker supplies a path.
   Recordings select by content, including when a file has been renamed. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <io.h>
#include <fcntl.h>
#include "custom.h"
#include "custom_validate.h"
#include "gameplay/missions/mission_slots.h"

int fc_stream_digest(FILE *,char [65]);
int fc_file_identity(const char *,char [65]);

typedef struct {
    WCHAR file[MAX_PATH];
    char label[MAX_PATH];
    ULONGLONG size;
    FILETIME updated;
    int selection_checked;
    char selected_sha[65];
} entry;
static entry *maps;
static int count,choice=-1,active,bound=-1;
static WCHAR folder[MAX_PATH],preferred[MAX_PATH];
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
    return CompareStringOrdinal(a->file,-1,b->file,-1,TRUE)-CSTR_EQUAL;
}
static void display_name(entry *e){
    /* Match the uppercase, squared PC labels. Retain the exact wide name
       separately for file access, so spaces and dotted versions survive. */
    int j=0;
    for(const WCHAR *p=e->file;*p;p++){
        WCHAR c=*p;
        if(c>=L'a' && c<=L'z')c-=L'a'-L'A';
        if(c>=0xdc00 && c<=0xdfff && p>e->file && p[-1]>=0xd800 && p[-1]<=0xdbff)continue;
        e->label[j++]=c>=32 && c<127?(char)c:'?';
    }
    e->label[j]=0;
}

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
        if(count==capacity){
            if(capacity>=32768){problem="TOO MANY FILES IN FOLDER.";break;}
            capacity=capacity?capacity*2:16;
            entry *next=realloc(maps,capacity*sizeof *maps);
            if(!next){problem="CANNOT ALLOCATE MAP LIST.";break;}
            maps=next;
        }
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
            if(CompareStringOrdinal(preferred,-1,e->file,-1,TRUE)==CSTR_EQUAL)choice=valid;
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
    const char *problem=open_folder();
    if(problem)return problem;
    return pin(choice,NULL);
}
const char *fc_custom_digest(const char *archive){
    return pinned && archive && !strcmp(archive,fc_pa_files[FC_CUSTOM_SLOT])?digest:NULL;
}
int fc_custom_open(void){
    if(!pinned || bound<0 || bound>=count)return -1;
    int fd=read_map(&maps[bound]);
    if(fd<0)return -1;
    BY_HANDLE_FILE_INFORMATION a,b;
    if(GetFileInformationByHandle((HANDLE)_get_osfhandle(_fileno(pinned)),&a) &&
       GetFileInformationByHandle((HANDLE)_get_osfhandle(fd),&b) &&
       a.dwVolumeSerialNumber==b.dwVolumeSerialNumber &&
       a.nFileIndexHigh==b.nFileIndexHigh && a.nFileIndexLow==b.nFileIndexLow)return fd;
    _close(fd);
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
