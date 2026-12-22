#ifndef FC_REWRITE_MEDIAOPS_FRAME_H
#define FC_REWRITE_MEDIAOPS_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_mediaops.h"
#include "native_mediaops.h"
#include <stdio.h>

#include <string.h>

/* A fill has an independent witness for the whole region. A zero count
   still records the original operation, including the byte remainder. */
static inline void mo_zero(uint32_t site,unsigned width) {
    uint32_t first=g_edi,count=g_ecx;
    if (count) memset((void *)ADDR(first),0,(size_t)count*width);
    g_edi+=width*count;
    g_ecx=0;
    (void)site;
}
#ifndef MEDIAOPS_WORD
typedef struct __attribute__((packed,may_alias)) { uint32_t word; } MediaDword;
#define MEDIAOPS_WORD(p) (((volatile MediaDword *)ADDR(p))->word)
#endif
static inline uint32_t mo_word(uint32_t p) {
    uint32_t value=MEDIAOPS_WORD(p);
    return value;
}
static inline void mo_put(uint32_t p,uint32_t value) {
    MEDIAOPS_WORD(p)=value;
}
static inline uint32_t mo_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void mo_put_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void mo_drop(uint32_t bytes) {
    player_add(g_esp,bytes);
    g_esp+=bytes;
}
static const FcServiceTrace mo_calls={0};

static inline void mo_call(uint32_t site,void (*child)(void)) {
    fc_service_direct(mo_calls,site,child);
}
/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void mo_method(uint32_t site,uint32_t addr,int cached) {
    fc_service_boundary(mo_calls,site,0);
    uint32_t target=cached?addr:mo_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (!child && (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target)))
        fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
    fc_service_resolved(mo_calls,site,target,child);
}

static inline void mo_service(uint32_t site,uint32_t slot) { mo_method(site,slot,0); }
static inline void mo_cached(uint32_t site) { mo_method(site,g_ebx,1); }

#ifndef FC_MEDIAOPS_RESUME
#define FC_MEDIAOPS_RESUME(pc) ((void)0)
#endif
#endif
