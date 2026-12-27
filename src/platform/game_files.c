/* Preflight, movie playback and live reads must agree on the physical
   spelling of every game file, including on case-sensitive volumes. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "game_files.h"
#include "gameplay/missions/mission_slots.h"
#include "maps/custom.h"
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <dirent.h>
#include <errno.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static int separator(char ch) {
    return ch=='/' || ch=='\\';
}

/* The saved PC roots are C:\ and .\. Composed paths may contain a
   doubled separator. Never pass a drive or parent directory to the OS. */
static int relative_path(const char *file,char out[FC_GAME_PATH_CAPACITY]) {
    if (!file || separator(*file)) return 0;
    if ((*file=='C' || *file=='c') && file[1]==':' && separator(file[2])) file+=3;
    size_t at=0;
    while (*file) {
        while (separator(*file)) ++file;
        if (!*file) return 0;
        size_t len=strcspn(file,"/\\:");
        if (file[len]==':' || (len==2 && !memcmp(file,"..",2))) return 0;
        if (len!=1 || *file!='.') {
            if (at+len+2>FC_GAME_PATH_CAPACITY) return 0;
            if (at) out[at++]='/';
            memcpy(out+at,file,len);
            at+=len;
        }
        file+=len;
    }
    out[at]=0;
    return at!=0;
}

static int resolve(const char *file,char *path,size_t capacity) {
    if (!capacity) return 0;
    path[0]=0;
    for (const char *part=file;;) {
        const char *sep=strchr(part,'/');
        size_t len=sep?(size_t)(sep-part):strlen(part),at=strlen(path);
        if (!len || at+len+(sep?2:1)>capacity) return 0;
        unsigned count=0;
#ifdef _WIN32
        strcpy(path+at,"*");
        WIN32_FIND_DATAA row;
        HANDLE dir=FindFirstFileA(path,&row);
        if (dir==INVALID_HANDLE_VALUE) return 0;
        DWORD attrs=0;
        do {
            if (strlen(row.cFileName)==len && !_strnicmp(part,row.cFileName,len)) {
                ++count;
                memcpy(path+at,row.cFileName,len+1);
                attrs=row.dwFileAttributes;
            }
        } while (FindNextFileA(dir,&row));
        DWORD err=GetLastError();
        FindClose(dir);
        if (count>1) {
            fprintf(stderr,"ambiguous game path file=%s component=%.*s matches=%u\n",
                    file,(int)len,part,count);
            return -1;
        }
        if (count!=1 || err!=ERROR_NO_MORE_FILES ||
            !!sep!=!!(attrs&FILE_ATTRIBUTE_DIRECTORY)) return 0;
#else
        DIR *dir=opendir(at?path:".");
        if (!dir) return 0;
        errno=0;
        struct dirent *row;
        while ((row=readdir(dir))) {
            if (strlen(row->d_name)==len && !strncasecmp(part,row->d_name,len)) {
                ++count;
                memcpy(path+at,row->d_name,len+1);
            }
        }
        int err=errno;
        closedir(dir);
        if (count>1) return -1;
        struct stat st;
        if (err || count!=1 || stat(path,&st)) return 0;
        if (sep?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode)) return 0;
#endif
        if (!sep) return 1;
        strcpy(path+at+len,"/");
        part=sep+1;
    }
}

int fc_game_file_path(const char *requested,char *path,size_t capacity) {
    char file[FC_GAME_PATH_CAPACITY];
    if (!relative_path(requested,file)) return 0;
    return resolve(file,path,capacity);
}

int fc_game_movie_path(const char *requested,char *path,size_t capacity) {
    if (fc_game_file_path(requested,path,capacity)!=1) return 0;
    FILE *file=fopen(path,"rb");
    if (!file) return 0;
    fclose(file);
    return 1;
}

/* fc_custom_open returns a new descriptor only after checking the pinned
   map's identity. A failed check must never fall back to the stock map. */
static FILE *open_custom(void) {
    int fd=fc_custom_open();
    if (fd<0) return NULL;
#ifdef _WIN32
    FILE *file=_fdopen(fd,"rb");
    if (!file) _close(fd);
#else
    FILE *file=fdopen(fd,"rb");
    if (!file) close(fd);
#endif
    return file;
}

/* The main thread owns opens and closes, including the archive read by
   the worker. Report live streams at the same mission checkpoints. */
static unsigned open_files;

FILE *fc_game_open(const char *requested) {
    char file[FC_GAME_PATH_CAPACITY];
    if (!relative_path(requested,file)) return NULL;
    const char *last=strrchr(file,'/');
    const char *archive=last?fc_archive_name(last+1):NULL;
    FILE *stream;
    if (archive && last-file>=8 && !strncasecmp(last-8,"missions",8) &&
        (last-file==8 || last[-9]=='/') && fc_custom_digest(archive)) {
        stream=open_custom();
        fprintf(stderr,"custom open archive=%s ok=%d\n",archive,stream!=NULL);
    } else {
        char path[FC_GAME_PATH_CAPACITY];
        if (resolve(file,path,sizeof path)!=1) return NULL;
        stream=fopen(path,"rb");
        if (stream) fprintf(stderr,"game file=./%s ok\n",file);
    }
    if (stream) {
        ++open_files;
        if (archive) fc_visit_archive(archive);
    }
    return stream;
}

void fc_game_close(FILE *file) {
    if (!file) return;
    fclose(file);
    --open_files;
}

int fc_game_exists(const char *requested) {
    FILE *file=fc_game_open(requested);
    if (!file) return 0;
    fc_game_close(file);
    return 1;
}

unsigned fc_game_files_open(void) {
    return open_files;
}
