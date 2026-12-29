#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#elif !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include "platform/win_output.h"
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* Shared with panel_ffi/screenshots.rs. Only the native file handle
   and (on Windows) the absolute path for rollback survive a call. */
typedef struct {
#ifdef _WIN32
    HANDLE file;
    wchar_t path[FC_OUTPUT_CAP];
#else
    int file;
#endif
} Shot;

/* Keep the exclusive handle throughout encoding. SDL_SavePNG_IO accepts
   any positive write count, so explicitly reject a partial PNG. */
static size_t SDLCALL write_png(void *user,const void *bytes,size_t size,SDL_IOStatus *status){
    Shot *shot=user;
#ifdef _WIN32
    DWORD wrote;
    if(size<=MAXDWORD && WriteFile(shot->file,bytes,(DWORD)size,&wrote,NULL) && wrote==size)return size;
#else
    ssize_t wrote;
    do wrote=write(shot->file,bytes,size);while(wrote<0 && errno==EINTR);
    if(wrote>=0 && (size_t)wrote==size)return size;
#endif
    *status=SDL_IO_STATUS_ERROR;
    SDL_SetError("Incomplete PNG write");
    return 0;
}

int fc_shot_directory(const char *folder,uint32_t *pid){
#ifdef _WIN32
    WCHAR root[FC_OUTPUT_CAP];
    if(!fc_output_path(folder,root) ||
       (!CreateDirectoryW(root,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS))return -1;
    DWORD attr=GetFileAttributesW(root);
    if(attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY) ||
       (attr&FILE_ATTRIBUTE_REPARSE_POINT))return -1;
    *pid=GetCurrentProcessId();
    return 0;
#else
    if(mkdir(folder,0700) && errno!=EEXIST)return -1;
    *pid=(uint32_t)getpid();
    return open(folder,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
#endif
}

/* 1 opened, 0 name taken, -1 other error. */
int fc_shot_create(int dir,const char *name,Shot *shot){
#ifdef _WIN32
    (void)dir;
    if(!fc_output_path(name,shot->path))return -1;
    shot->file=CreateFileW(shot->path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(shot->file==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_EXISTS?0:-1;
#else
    shot->file=openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(shot->file<0)return errno==EEXIST?0:-1;
#endif
    return 1;
}

/* Finish always releases the handle. Passing no image skips encoding.
   1 success, 0 close failed, -1 encode failed. */
int fc_shot_finish(Shot *shot,SDL_Surface *image){
    int encoded=1;
    if(image){
        SDL_IOStreamInterface io;
        SDL_INIT_INTERFACE(&io);
        io.write=write_png;
        SDL_IOStream *stream=SDL_OpenIO(&io,shot);
        encoded=stream && SDL_SavePNG_IO(image,stream,true);
    }
#ifdef _WIN32
    int closed=CloseHandle(shot->file)!=0;
#else
    int closed=!close(shot->file);
#endif
    return encoded?closed:-1;
}

int fc_shot_remove(int dir,const char *name,const Shot *shot){
#ifdef _WIN32
    (void)dir;
    (void)name;
    return DeleteFileW(shot->path);
#else
    (void)shot;
    return !unlinkat(dir,name,0);
#endif
}
