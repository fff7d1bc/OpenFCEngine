/* Reserve a fresh replay inside the selected directory. From launch
   until join, only the writer thread uses the returned stream. */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#include <windows.h>
#include "platform/win_output.h"
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

int fc_capture_length(FILE *stream){
#ifdef _WIN32
    long length=_filelength(_fileno(stream));
#else
    struct stat status;
    off_t length=fstat(fileno(stream),&status)?-1:status.st_size;
#endif
    return length>=0 && length<=INT32_MAX?(int)length:-1;
}

/* UTC components shared with the Rust recording-name formatter. */
typedef struct {
    uint32_t year,month,day,hour,minute,second,millisecond,pid;
} CaptureStamp;

int fc_capture_clock(CaptureStamp *out){
#ifdef _WIN32
    SYSTEMTIME now;
    GetSystemTime(&now);
    *out=(CaptureStamp){now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,
                        now.wSecond,now.wMilliseconds,GetCurrentProcessId()};
#else
    struct timespec now;
    struct tm utc;
    if(clock_gettime(CLOCK_REALTIME,&now) || !gmtime_r(&now.tv_sec,&utc))return 0;
    *out=(CaptureStamp){utc.tm_year+1900,utc.tm_mon+1,utc.tm_mday,utc.tm_hour,
                        utc.tm_min,utc.tm_sec,now.tv_nsec/1000000,getpid()};
#endif
    return 1;
}

FILE *fc_new_capture(const char *root,const char *relative,const char *leaf){
    FILE *stream;
#ifdef _WIN32
    (void)leaf;
    wchar_t path[FC_OUTPUT_CAP];
    if(!fc_output_path(root,path))return NULL;
    if(!CreateDirectoryW(path,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS)return NULL;
    DWORD attr=GetFileAttributesW(path);
    if(attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_REPARSE_POINT) || !(attr&FILE_ATTRIBUTE_DIRECTORY)) return NULL;
    if(!fc_output_path(relative,path))return NULL;
    /* FILE_SHARE_READ lets fc_pin_written_match open the flushed recording
       before the writer closes it. Catalogue readers deny write sharing,
       so they still skip the file while this handle is open. */
    HANDLE handle=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(handle==INVALID_HANDLE_VALUE)return NULL;
    int fd=_open_osfhandle((intptr_t)handle,_O_BINARY|_O_WRONLY);
    if(fd<0) {CloseHandle(handle);return NULL;}
    stream=_fdopen(fd,"wb");
    if(!stream){_close(fd);return NULL;}
#else
    (void)relative;
    if(mkdir(root,0700) && errno!=EEXIST)return NULL;
    int dir=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(dir<0)return NULL;
    int flags=O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC;
#ifdef __APPLE__
    flags|=O_EXLOCK|O_NONBLOCK;
#endif
    int fd=openat(dir,leaf,flags,0600);
    close(dir);
    if(fd<0)return NULL;
#ifndef __APPLE__
    if(flock(fd,LOCK_EX|LOCK_NB)){close(fd);return NULL;}
#endif
    stream=fdopen(fd,"wb");
    if(!stream){close(fd);return NULL;}
#endif
    return stream;
}
