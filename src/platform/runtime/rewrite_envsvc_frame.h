#ifndef FC_REWRITE_ENVSVC_FRAME_H
#define FC_REWRITE_ENVSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_envsvc.h"
#include "native_envsvc.h"

/* Do not interpret guest addresses as host strings or environment pointers.
   Dynamic references include aliasing pointers into an ancestor's frame. */
static inline uint32_t env_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t env_word(uint32_t p) { return env_read(p,4); }
static inline uint32_t env_half(uint32_t p) { return env_read(p,2); }
static inline uint32_t env_byte(uint32_t p) { return env_read(p,1); }
static inline void env_write(uint32_t p,uint32_t v,unsigned n) {
    if (n==4) MEM32(p)=v;
    else MEM8(p)=v=(uint8_t)v;
}
static inline void env_put(uint32_t p,uint32_t value) { env_write(p,value,4); }
static inline void env_put8(uint32_t p,uint32_t value) { env_write(p,value,1); }
static inline uint32_t env_save4(uint32_t top) {
    fc_frame_save(top);
    return top-16;
}
static inline void env_restore4(uint32_t frame) {
    fc_frame_restore(frame+16);
}
static const FcServiceTrace env_calls={0};

static inline void env_call(uint32_t frame,uint32_t site,void (*child)(void),
                            const uint32_t *args,unsigned n) {
    fc_service_cdecl(env_calls,frame,site,child,args,n);
}
#define ENV_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    env_call(frame,site,child,arguments,sizeof arguments/sizeof *arguments); \
} while(0)

/* The byte and wide environment retrieval calls cache their addresses
   before probing either choice. Every other service reads the live slot. */
static inline void env_service(uint32_t frame,uint32_t site,uint32_t slot,uint32_t cached,
                               const uint32_t *args,unsigned n) {
    fc_frame_arguments(frame,args,n);
    fc_service_boundary(env_calls,site,0);
    uint32_t target=slot?env_word(slot):cached;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    fc_service_resolved(env_calls,site,target,child);
}
#define ENV_SERVICE(frame,site,slot,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    env_service(frame,site,slot,0,arguments,sizeof arguments/sizeof *arguments); \
} while(0)

/* GetOEMCP and GetACP take no arguments. These two JMPs borrow the
   resolver's return slot. Do not push another or restore g_cur_func. */
static inline void env_page_tail(uint32_t site,uint32_t slot) {
    fc_service_boundary(env_calls,site,0);
    uint32_t target=env_word(slot);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) {
        child();
    } else if (target!=RECOMP_RETADDR) recomp_itail_miss(target);
    fc_service_boundary(env_calls,site,1);
}

static inline void env_copy(uint32_t dst,uint32_t src,uint32_t count,unsigned width) {
    for (uint32_t i=0;i<count;++i) {
        env_write(dst,env_read(src,width),width);
        src+=width;
        dst+=width;
    }
}
#endif
