#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <errno.h>
#include "winport.h"
#undef getcwd
/* Keep CRT descriptors binary: PE images and game archives must not pass through CRLF translation. */
static void __attribute__((constructor)) winport_init(void) { _set_fmode(_O_BINARY); }
int winport_pagesize(void) { SYSTEM_INFO si; GetSystemInfo(&si); return (int)si.dwPageSize; }
long winport_cpu_count(void) { SYSTEM_INFO si; GetSystemInfo(&si); return (long)si.dwNumberOfProcessors; }

/* The reader spends most of its life waiting on one event. The MinGW
   usleep(200) used by the generic wait loop truncates to Sleep(0).
   Instead sleep until a signal, close or timeout. A signal in the gap
   between dropping the guest lock and sleeping changes the ticket too.
   There are no per-handle host resources to outlive a close. */
static SRWLOCK event_lock=SRWLOCK_INIT;
static CONDITION_VARIABLE event_changed=CONDITION_VARIABLE_INIT;
static uint64_t event_generation;
uint64_t winport_event_ticket(void) {
    AcquireSRWLockShared(&event_lock);
    uint64_t ticket=event_generation;
    ReleaseSRWLockShared(&event_lock);
    return ticket;
}
void winport_event_notify(void) {
    AcquireSRWLockExclusive(&event_lock);
    ++event_generation;
    WakeAllConditionVariable(&event_changed);
    ReleaseSRWLockExclusive(&event_lock);
}
void winport_event_wait(uint64_t ticket,uint32_t timeout_ms) {
    AcquireSRWLockExclusive(&event_lock);
    int failed=0;
    if(ticket==event_generation &&
       !SleepConditionVariableSRW(&event_changed,&event_lock,timeout_ms,0))
        failed=GetLastError()!=ERROR_TIMEOUT;
    ReleaseSRWLockExclusive(&event_lock);
    if(failed) Sleep(1);
}

void *winport_reserve(void *want, uint64_t size) { return VirtualAlloc(want, (SIZE_T)size, MEM_RESERVE, PAGE_NOACCESS); }
static uint64_t mapping_generation;
int winport_remap(void *p, uint64_t size, int prot) {
    __atomic_add_fetch(&mapping_generation,1,__ATOMIC_RELAXED);
    if (!VirtualFree(p, (SIZE_T)size, MEM_DECOMMIT)) return -1;
    if (!prot) return 0;
    return VirtualAlloc(p, (SIZE_T)size, MEM_COMMIT, PAGE_READWRITE) == p ? 0 : -1;
}
/* The guest lock serializes reads. Stock producers can yield between
   checks, so discard positive results on any mapping change, including
   release, zero and a failed recommit. Never cache a negative result. */
int winport_readable(winport_read_cache *cache,const void *ptr,size_t bytes) {
    uintptr_t at=(uintptr_t)ptr;
    if(!at || !bytes || bytes>UINTPTR_MAX-at)return 0;
    uint64_t generation=__atomic_load_n(&mapping_generation,__ATOMIC_RELAXED);
    if(cache->generation!=generation){
        cache->count=0;
        cache->generation=generation;
    }
    cache->checks++;
    uintptr_t end=at+bytes;
    for(unsigned i=0;i<cache->count;i++)
        if(at>=cache->spans[i].lo && end<=cache->spans[i].hi)return 1;
    while(at<end){
        MEMORY_BASIC_INFORMATION m;
        cache->queries++;
        if(!VirtualQuery((const void *)at,&m,sizeof m) || m.State!=MEM_COMMIT ||
           (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return 0;
        uintptr_t lo=(uintptr_t)m.BaseAddress,hi=lo+m.RegionSize;
        if(at<lo || at>=hi)return 0;
        /* VirtualQuery can start partway into a region. A later check
           at a lower address can cover the same suffix. */
        unsigned i=0;
        while(i<cache->count && cache->spans[i].hi!=hi)i++;
        if(i<cache->count){
            if(lo<cache->spans[i].lo)cache->spans[i].lo=lo;
        }else if(cache->count<sizeof cache->spans/sizeof cache->spans[0]){
            cache->spans[i].lo=lo;
            cache->spans[i].hi=hi;
            cache->count++;
        }
        at=hi;
    }
    return 1;
}
static char *slashes(char *p) { if (p) for (char *s=p; *s; ++s) if (*s=='\\') *s='/'; return p; }
char *winport_realpath(const char *p, char *out) {
    struct stat st; if (stat(p,&st)) return NULL;
    return slashes(_fullpath(out,p,out ? 4096 : 0));
}
char *winport_getcwd(char *p, size_t n) { return slashes(_getcwd(p,(int)n)); }
int winport_exe_path(char *p, size_t n) { DWORD len=GetModuleFileNameA(NULL,p,(DWORD)n); if (!len || len>=n) return 0; slashes(p); return 1; }
int winport_setenv(const char *key,const char *v,int overwrite) { if (!overwrite && getenv(key)) return 0; return _putenv_s(key,v); }
int statvfs(const char *p,struct statvfs *s) {
    ULARGE_INTEGER avail,total,freeb; if (!GetDiskFreeSpaceExA(p,&avail,&total,&freeb)) { errno=ENOENT; return -1; }
    s->f_bsize=s->f_frsize=4096; s->f_blocks=total.QuadPart/4096; s->f_bfree=freeb.QuadPart/4096; s->f_bavail=avail.QuadPart/4096; return 0;
}
int winport_futimens(int fd,const struct timespec ts[2]) {
    FILETIME ft[2]; for(int i=0;i<2;++i) { uint64_t v=((uint64_t)ts[i].tv_sec+11644473600ULL)*10000000ULL+ts[i].tv_nsec/100; ft[i].dwLowDateTime=(DWORD)v; ft[i].dwHighDateTime=(DWORD)(v>>32); }
    return SetFileTime((HANDLE)_get_osfhandle(fd),NULL,ts[0].tv_nsec==UTIME_OMIT ? NULL : &ft[0],ts[1].tv_nsec==UTIME_OMIT ? NULL : &ft[1]) ? 0 : -1;
}
ssize_t winport_pread(int fd,void *buf,size_t n,off_t off) {
    /* Guest callbacks are serialized by the retained machine lock. */
    __int64 old=_lseeki64(fd,0,SEEK_CUR); if(old<0 || _lseeki64(fd,off,SEEK_SET)<0) return -1;
    int r=_read(fd,buf,(unsigned)n); if(_lseeki64(fd,old,SEEK_SET)<0) return -1; return r;
}
int32_t winport_timezone(void) { time_t now=time(NULL); struct tm local,utc; localtime_s(&local,&now); gmtime_s(&utc,&now); return (int32_t)(_mkgmtime(&local)-_mkgmtime(&utc)); }
