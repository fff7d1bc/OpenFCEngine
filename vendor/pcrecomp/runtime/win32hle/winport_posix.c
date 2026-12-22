/* Native services for the based (64-bit host) guest allocator. */
#include "winport.h"
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <pthread.h>
#include <string.h>
#include <limits.h>

int winport_pagesize(void) { return getpagesize(); }
long winport_cpu_count(void) { return sysconf(_SC_NPROCESSORS_ONLN); }
#ifdef __APPLE__
int winport_exe_path(char *dest,size_t cap) {
    char raw[PATH_MAX],path[PATH_MAX];
    uint32_t size=sizeof raw;
    if(_NSGetExecutablePath(raw,&size) || !realpath(raw,path) || strlen(path)>=cap)return 0;
    strcpy(dest,path);
    return 1;
}
#else
int winport_exe_path(char *dest,size_t cap) {
    char path[PATH_MAX];
    if(!realpath("/proc/self/exe",path) || strlen(path)>=cap)return 0;
    strcpy(dest,path);
    return 1;
}
#endif
int32_t winport_timezone(void) {
    time_t now=time(NULL);
    struct tm here;
    return localtime_r(&now,&here)?(int32_t)here.tm_gmtoff:0;
}

static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static uint64_t generation;
uint64_t winport_event_ticket(void) {
    pthread_mutex_lock(&lock);
    uint64_t t=generation;
    pthread_mutex_unlock(&lock);
    return t;
}
void winport_event_notify(void) {
    pthread_mutex_lock(&lock);
    generation++;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}
void winport_event_wait(uint64_t t,uint32_t ms) {
    struct timespec delay={ms/1000,(ms%1000)*1000000L};
    pthread_mutex_lock(&lock);
    if(t==generation) {
        if(ms==UINT32_MAX)pthread_cond_wait(&changed,&lock);
#ifdef __APPLE__
        else pthread_cond_timedwait_relative_np(&changed,&lock,&delay);
#else
        else {
            struct timespec until;
            if(!clock_gettime(CLOCK_MONOTONIC, &until)) {
                until.tv_nsec+=delay.tv_nsec;
                until.tv_sec+=delay.tv_sec+until.tv_nsec/1000000000L;
                until.tv_nsec%=1000000000L;
                pthread_cond_clockwait(&changed,&lock,CLOCK_MONOTONIC,&until);
            }
        }
#endif
    }
    pthread_mutex_unlock(&lock);
}

/* Only guest_mem.c owns mappings in this one arena. Track readability in
   host-page units. Zeroing a partial page does not change its protection. */
static uintptr_t arena;
static size_t span,page;
static unsigned char *readable;
static pthread_mutex_t vm_lock=PTHREAD_MUTEX_INITIALIZER;
void *winport_reserve(void *want,uint64_t size) {
    if(arena || size!=UINT64_C(0x100000000))return NULL;
    page=getpagesize();
    void *p=mmap(want,size,PROT_NONE,MAP_PRIVATE|MAP_ANON,-1,0);
    if(p==MAP_FAILED)return NULL;
    if((want && want!=p) || !(readable=calloc(size/page,1))) {
        munmap(p,size);
        return NULL;
    }
    arena=(uintptr_t)p;
    span=size;
    return p;
}
int winport_remap(void *p,uint64_t bytes,int prot) {
    uintptr_t off=(uintptr_t)p-arena;
    if(!arena || !bytes || off>=span || bytes>span-off || off%page || bytes%page)return -1;
    pthread_mutex_lock(&vm_lock);
    void *q=mmap(p,bytes,prot,MAP_PRIVATE|MAP_ANON|MAP_FIXED,-1,0);
    memset(readable+off/page,q==p && (prot&PROT_READ),bytes/page);
    pthread_mutex_unlock(&vm_lock);
    return q==p?0:-1;
}
int winport_readable(winport_read_cache *cache,const void *ptr,size_t bytes) {
    uintptr_t off=(uintptr_t)ptr-arena;
    if(!arena || !bytes || off>=span || bytes>span-off)return 0;
    size_t first=off/page,last=(off+bytes-1)/page;
    cache->checks++;
    pthread_mutex_lock(&vm_lock);
    int ok=!memchr(readable+first,0,last-first+1);
    pthread_mutex_unlock(&vm_lock);
    return ok;
}
