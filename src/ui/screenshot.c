#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#elif !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "screenshot.h"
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

#define SHOTS "OpenFCEngine-screenshots"
typedef struct {
    char name[128];
#ifdef _WIN32
    wchar_t path[FC_OUTPUT_CAP];
    HANDLE file;
#else
    int file;
#endif
} screenshot;

/* Keep the exclusive handle throughout encoding. SDL_SavePNG_IO accepts
   any positive write count, so explicitly reject a partial PNG. */
static size_t SDLCALL write_png(void *user,const void *bytes,size_t size,SDL_IOStatus *status){
    screenshot *shot=user;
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

static int valid_label(const char *s){
    if(!s || !*s)return 0;
    size_t n=strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_");
    return n<=32 && !s[n];
}

int fc_save_screenshots(SDL_Surface *primary,const char *label,SDL_Surface *other,const char *other_label){
    SDL_Surface *frame[]={primary,other};
    const char *names[]={label,other_label};
    int count=other?2:1;
    SDL_Time now;
    SDL_DateTime t;
    if(!primary || !valid_label(label) || (other && !valid_label(other_label)))return 0;
    const char *phase="clock";
    if(!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now,&t,false))goto failed;
    phase="directory";
#ifdef _WIN32
    wchar_t root[FC_OUTPUT_CAP];
    if(!fc_output_path(SHOTS,root) ||
       (!CreateDirectoryW(root,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS))goto failed;
    DWORD attr=GetFileAttributesW(root);
    if(attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY) ||
       (attr&FILE_ATTRIBUTE_REPARSE_POINT))goto failed;
    unsigned long pid=GetCurrentProcessId();
#else
    if(mkdir(SHOTS,0700) && errno!=EEXIST)goto failed;
    int dir=open(SHOTS,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(dir<0)goto failed;
    unsigned long pid=(unsigned long)getpid();
#endif
    SDL_IOStreamInterface io;
    SDL_INIT_INTERFACE(&io);
    io.write=write_png;
    static unsigned serial;
    screenshot shots[2];
    int ok=0;
    for(int attempt=0;attempt<16;attempt++){
        /* Reserve the whole pair before encoding either side. Only remove
           files we created, including when a second name was taken. */
        unsigned id=++serial;
        int opened=0,collision=0;
        phase="create";
        for(int i=0;i<count;i++){
            screenshot *s=&shots[i];
            int n=snprintf(s->name,sizeof s->name,"shot-%04d%02d%02d-%02d%02d%02d-%03d-%lu-%u-%s%s.png",
                t.year,t.month,t.day,t.hour,t.minute,t.second,t.nanosecond/1000000,pid,id,names[i],
                i && !SDL_strcasecmp(label,other_label)?"-2":"");
            if(n<=0 || (size_t)n>=sizeof s->name)break;
#ifdef _WIN32
            char relative[MAX_PATH];
            snprintf(relative,sizeof relative,SHOTS "/%s",s->name);
            if(!fc_output_path(relative,s->path))break;
            s->file=CreateFileW(s->path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
            if(s->file==INVALID_HANDLE_VALUE){collision=GetLastError()==ERROR_FILE_EXISTS;break;}
#else
            s->file=openat(dir,s->name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
            if(s->file<0){collision=errno==EEXIST;break;}
#endif
            opened++;
        }
        ok=opened==count;
        for(int i=0;i<opened;i++){
            screenshot *s=&shots[i];
            if(ok){
                phase="encode";
                SDL_IOStream *stream=SDL_OpenIO(&io,s);
                ok=stream && SDL_SavePNG_IO(frame[i],stream,true);
                if(ok)phase="close";
            }
#ifdef _WIN32
            if(!CloseHandle(s->file))ok=0;
#else
            if(close(s->file))ok=0;
#endif
        }
        if(ok)break;
        for(int i=0;i<opened;i++){
#ifdef _WIN32
            int removed=DeleteFileW(shots[i].path);
#else
            int removed=!unlinkat(dir,shots[i].name,0);
#endif
            if(!removed)fprintf(stderr,"screenshot cleanup failed file=" SHOTS "/%s\n",shots[i].name);
        }
        if(!collision)break;
    }
#ifndef _WIN32
    close(dir);
#endif
    if(!ok)goto failed;
    for(int i=0;i<count;i++)
        fprintf(stderr,"screenshot file=" SHOTS "/%s width=%d height=%d\n",shots[i].name,frame[i]->w,frame[i]->h);
    return 1;
failed:
    fprintf(stderr,"screenshot failed directory=" SHOTS " phase=%s\n",phase);
    return 0;
}
