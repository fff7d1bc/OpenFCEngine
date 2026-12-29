/* Native enumeration, Unicode label masks and checked file handles.
   Rust owns the bounded catalogue and holds an open stream for retries. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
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
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

#include <stdint.h>
enum { MAP_NAME_CAP=260 };
_Static_assert(sizeof(wchar_t)==
#ifdef _WIN32
               2,
#else
               4,
#endif
               "map file name unit size");
/* Mirror chooser/files.rs. Stamp contains only fields checked by read_map. */
typedef struct {
    uint64_t size;
#ifdef _WIN32
    FILETIME updated;
#else
    int64_t seconds,nanos;
    uint64_t device,inode;
#endif
} Stamp;
#ifdef _WIN32
_Static_assert(sizeof(Stamp)==16 && MAX_PATH==MAP_NAME_CAP,"Windows map stamp");
#else
_Static_assert(sizeof(Stamp)==40,"POSIX map stamp");
#endif
enum { MAP_OK, MAP_READ, MAP_MISSING, MAP_DUPLICATE, MAP_NOT_FOLDER };
typedef int (*Visitor)(void *context,const wchar_t *label,const char *native,const Stamp *stamp);

int fc_map_compare(const void *left,const void *right){
#ifdef _WIN32
    return CompareStringOrdinal(left,-1,right,-1,TRUE)-CSTR_EQUAL;
#else
    return strcasecmp(left,right);
#endif
}

#ifdef _WIN32
/* Preserve names outside the stroke font using the Windows text renderer
   already on the host. The menu caches one tinted mask per visible row.
   A missing font or failed GDI allocation leaves the normal label usable. */
int fc_map_mask(const void *name,int width,int height,uint32_t *pixels){
    if(!name || width<1 || height<1 || width>INT_MAX/4 || height>INT_MAX/4 || !pixels)return 0;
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
        if(prev && face && DrawTextW(dc,name,-1,&area,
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

int fc_map_refresh(wchar_t *folder){
    static const WCHAR *const parts[]={L"mods",L"custom_missions"};
    folder[0]=0;
    for(unsigned i=0;i<2;i++){
        size_t at=wcslen(folder);
        wcscpy(folder+at,L"*");
        WIN32_FIND_DATAW row;
        HANDLE dir=FindFirstFileW(folder,&row);
        if(dir==INVALID_HANDLE_VALUE)return MAP_READ;
        int matches=0;
        DWORD attr=0;
        do {
            if(CompareStringOrdinal(row.cFileName,-1,parts[i],-1,TRUE)!=CSTR_EQUAL)continue;
            if(at+wcslen(row.cFileName)+2>MAP_NAME_CAP){FindClose(dir);return MAP_READ;}
            matches++;
            wcscpy(folder+at,row.cFileName);
            attr=row.dwFileAttributes;
        }while(FindNextFileW(dir,&row));
        DWORD err=GetLastError();
        FindClose(dir);
        if(err!=ERROR_NO_MORE_FILES)return MAP_READ;
        if(!matches)return MAP_MISSING;
        if(matches!=1)return MAP_DUPLICATE;
        if(!(attr&FILE_ATTRIBUTE_DIRECTORY) || (attr&FILE_ATTRIBUTE_REPARSE_POINT))
            return MAP_NOT_FOLDER;
        wcscat(folder,L"\\");
    }
    return MAP_OK;
}
static int read_map(const wchar_t *folder,const void *name,const Stamp *stamp){
    WCHAR path[MAX_PATH];
    if(wcslen(folder)+wcslen(name)>=MAX_PATH)return -1;
    wcscpy(path,folder);
    wcscat(path,name);
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE)return -1;
    BY_HANDLE_FILE_INFORMATION info;
    int fd=-1;
    if(GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,&info) &&
       !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) &&
       (((ULONGLONG)info.nFileSizeHigh<<32)|info.nFileSizeLow)==stamp->size &&
       !CompareFileTime(&info.ftLastWriteTime,&stamp->updated))
        fd=_open_osfhandle((intptr_t)h,_O_RDONLY|_O_BINARY|_O_NOINHERIT);
    if(fd<0)CloseHandle(h);
    return fd;
}
int fc_map_entries(const wchar_t *folder,void *context,Visitor visit){
    WCHAR pattern[MAX_PATH];
    if(wcslen(folder)+2>MAX_PATH)return MAP_READ;
    wcscpy(pattern,folder);
    wcscat(pattern,L"*");
    WIN32_FIND_DATAW row;
    HANDLE dir=FindFirstFileW(pattern,&row);
    if(dir==INVALID_HANDLE_VALUE)return MAP_READ;
    int status=MAP_OK;
    do {
        if(row.cFileName[0]==L'.' || (row.dwFileAttributes&
           (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT)))continue;
        Stamp stamp={((uint64_t)row.nFileSizeHigh<<32)|row.nFileSizeLow,row.ftLastWriteTime};
        WCHAR label[MAP_NAME_CAP]={0};
        wcscpy(label,row.cFileName);
        status=visit(context,label,NULL,&stamp);
    }while(!status && FindNextFileW(dir,&row));
    if(!status && GetLastError()!=ERROR_NO_MORE_FILES)status=MAP_READ;
    FindClose(dir);
    return status;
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
int fc_map_mask(const void *name,int w,int h,uint32_t *pixels){
    if(!name || w<1 || h<1 || w>INT_MAX/4 || h>INT_MAX/4 || !pixels)return 0;
    /* Each uncached label takes one font-library reference. The rendered
       surface is independent of the font and survives a matching quit. */
    if(!TTF_Init())return 0;
#ifdef __APPLE__
    TTF_Font *font=TTF_OpenFont("/System/Library/Fonts/Supplemental/Arial Unicode.ttf",h*4/5);
    if(!font)font=TTF_OpenFont("/System/Library/Fonts/Supplemental/Arial.ttf",h*4/5);
    if(!font)font=TTF_OpenFont("/System/Library/Fonts/Helvetica.ttc",h*4/5);
#else
    TTF_Font *font=TTF_OpenFont("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",h*4/5);
#endif
    SDL_Surface *text=NULL;
    if(font){
        text=TTF_RenderText_Blended(font,name,0,(SDL_Color){255,255,255,255});
        TTF_CloseFont(font);
    }
    TTF_Quit();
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
int fc_map_refresh(wchar_t *folder){(void)folder;return MAP_OK;}
static int map_dir(void){
    int mods=open("mods",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(mods<0)return -1;
    int dir=openat(mods,"custom_missions",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    int err=errno;
    close(mods);
    errno=err;
    return dir;
}
static int read_map(const wchar_t *folder,const void *name,const Stamp *stamp){
    (void)folder;
    int dir=map_dir();
    if(dir<0)return -1;
    int fd=openat(dir,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    close(dir);
    if(fd<0)return -1;
    struct stat st;
    if(!fstat(fd,&st) && S_ISREG(st.st_mode) && stamp->size==(uint64_t)st.st_size &&
       stamp->device==st.st_dev && stamp->inode==st.st_ino){
        struct timespec updated=map_modified(&st);
        if(stamp->seconds==updated.tv_sec && stamp->nanos==updated.tv_nsec)return fd;
    }
    close(fd);
    return -1;
}
int fc_map_entries(const wchar_t *folder,void *context,Visitor visit){
    (void)folder;
    int fd=map_dir();
    if(fd<0)return errno==ENOENT?MAP_MISSING:MAP_READ;
    DIR *dir=fdopendir(fd);
    if(!dir){close(fd);return MAP_READ;}
    int status=MAP_OK;
    while(!status){
        errno=0;
        struct dirent *row=readdir(dir);
        if(!row){if(errno)status=MAP_READ;break;}
        struct stat st;
        if(row->d_name[0]=='.' || fstatat(fd,row->d_name,&st,AT_SYMLINK_NOFOLLOW) ||
           !S_ISREG(st.st_mode))continue;
        struct timespec modified=map_modified(&st);
        Stamp stamp={(uint64_t)st.st_size,modified.tv_sec,modified.tv_nsec,st.st_dev,st.st_ino};
        wchar_t label[MAP_NAME_CAP]={0};
        /* Even an unrepresentable regular file reaches the catalogue's
           capacity check. Its null label prevents publication. */
        int valid=strlen(row->d_name)<PATH_MAX &&
                  mbstowcs(label,row->d_name,MAP_NAME_CAP)<MAP_NAME_CAP;
        status=visit(context,valid?label:NULL,row->d_name,&stamp);
    }
    closedir(dir);
    return status;
}
#endif

FILE *fc_map_stream(const wchar_t *folder,const void *name,const Stamp *stamp){
    int fd=read_map(folder,name,stamp);
    if(fd<0)return NULL;
#ifdef _WIN32
    FILE *f=_fdopen(fd,"rb");
    if(!f)_close(fd);
#else
    FILE *f=fdopen(fd,"rb");
    if(!f)close(fd);
#endif
    return f;
}

/* A new descriptor needs its own position and the same underlying file. */
int fc_map_reopen(const wchar_t *folder,const void *name,const Stamp *stamp,FILE *pinned){
    if(!pinned)return -1;
    int fd=read_map(folder,name,stamp);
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
