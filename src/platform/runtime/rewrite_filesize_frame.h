#ifndef FC_REWRITE_FILESIZE_FRAME_H
#define FC_REWRITE_FILESIZE_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_filesize.h"
#include "native_filesize.h"

static inline uint32_t fsz_observe(uint32_t p,uint32_t value,unsigned n,unsigned store) {
    (void)p;
    (void)n;
    (void)store;
    return value;
}
static inline uint32_t fsz_word(uint32_t p) {
    return fsz_observe(p,MEM32(p),4,0);
}
static inline uint32_t fsz_byte(uint32_t p) {
    return fsz_observe(p,MEM8(p),1,0);
}
static inline void fsz_store(uint32_t p,uint32_t value) {
    MEM32(p)=value;
    (void)fsz_observe(p,value,4,1);
}
static inline void fsz_store8(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
    (void)fsz_observe(p,(uint8_t)value,1,1);
}

/* Stack reservations need not be dword multiples. The real file resize
   caller always requests 0x1004 bytes. Keep the final touch volatile,
   including a repeated read on exact page multiples and no allocation. */
#ifndef FC_FILESIZE_STACK32
typedef struct __attribute__((packed,may_alias)) { uint32_t value; } FszStackWord;
#define FC_FILESIZE_STACK32(p) (((volatile FszStackWord *)ADDR(p))->value)
#endif
static inline uint32_t fsz_touch(uint32_t p) {
    return fsz_observe(p,FC_FILESIZE_STACK32(p),4,0);
}

static inline void fsz_child(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void fsz_invoke(void (*child)(void),uint32_t target) {
    uint32_t owner=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=owner;
}
static inline void fsz_cdecl(uint32_t site,void (*child)(void),unsigned bytes) {
    fsz_child(site,0);
    fsz_invoke(child,0);
    fsz_child(site,1);
    if (bytes) {
        player_add(g_esp,bytes);
        g_esp+=bytes;
    }
}
#define FSZ_CALL(top,site,child,...) do { \
    const uint32_t fsz_args[]={__VA_ARGS__}; \
    const unsigned fsz_n=sizeof fsz_args/sizeof fsz_args[0]; \
    g_esp=(top)-4*fsz_n; \
    for (unsigned fsz_i=fsz_n;fsz_i;--fsz_i) MEM32(g_esp+4*(fsz_i-1))=fsz_args[fsz_i-1]; \
    fsz_cdecl(site,child,4*fsz_n); \
} while(0)

static inline void fsz_service(uint32_t site,uint32_t iat) {
    fsz_child(site,0);
    uint32_t target=fsz_word(iat);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) fsz_invoke(child,target);
    else g_eax=0;
    fsz_child(site,1);
}
#endif
