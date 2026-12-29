/* Preflight, movie playback and live reads must agree on the physical
   spelling of every game file, including on case-sensitive volumes. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "game_files.h"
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

int fc_resolve_game_path(const char *file,char *path,size_t capacity) {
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

/* The picker lends a fresh descriptor for each pinned map open. */
FILE *fc_game_fdopen(int fd) {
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
