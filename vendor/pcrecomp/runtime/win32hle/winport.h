#ifndef FC_WINPORT_H
#define FC_WINPORT_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#ifndef FC_DESKTOP_PLAYER
#define FC_DESKTOP_PLAYER 1
#endif
#include <direct.h>
#include <fcntl.h>
#ifndef O_CLOEXEC
#define O_CLOEXEC _O_NOINHERIT
#endif
#define UTIME_OMIT -1L
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
struct statvfs { uint64_t f_bsize, f_frsize, f_blocks, f_bfree, f_bavail; };
int statvfs(const char *, struct statvfs *);
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/statvfs.h>
#include <strings.h>
#define WM_CLOSE 0x0010u
#define _strnicmp strncasecmp
#define _stricmp strcasecmp
static inline off_t winport_file_size(int fd) {
    struct stat st;
    return fstat(fd,&st) ? -1 : st.st_size;
}
#endif
int winport_pagesize(void);
long winport_cpu_count(void);
void *winport_reserve(void *, uint64_t);
int winport_remap(void *, uint64_t, int);
/* Ticket while holding the guest machine, wait outside it, then recheck
   the original object. A notification alone never consumes an event. */
uint64_t winport_event_ticket(void);
void winport_event_notify(void);
void winport_event_wait(uint64_t ticket, uint32_t timeout_ms);
/* One cache per synchronous guest consumer. Clear count at pass entry. */
typedef struct {
    struct {uintptr_t lo,hi;} spans[96];
    unsigned count,checks,queries;
    uint64_t generation;
} winport_read_cache;
int winport_readable(winport_read_cache *,const void *,size_t);
int winport_exe_path(char *, size_t);
int32_t winport_timezone(void);
#ifdef _WIN32
char *winport_realpath(const char *, char *);
char *winport_getcwd(char *, size_t);
int winport_setenv(const char *, const char *, int);
int winport_futimens(int, const struct timespec [2]);
ssize_t winport_pread(int, void *, size_t, off_t);
#define realpath winport_realpath
#define getcwd winport_getcwd
#define setenv winport_setenv
#define futimens winport_futimens
#define pread winport_pread
#define timegm _mkgmtime
static inline struct tm *localtime_r(const time_t *s, struct tm *t) { return localtime_s(t,s) ? NULL : t; }
static inline struct tm *gmtime_r(const time_t *s, struct tm *t) { return gmtime_s(t,s) ? NULL : t; }
#define mkdir(path,mode) _mkdir(path)
#ifndef _SC_NPROCESSORS_ONLN
#define _SC_NPROCESSORS_ONLN 1001
#define sysconf(key) winport_cpu_count()
#endif
#endif
#endif
