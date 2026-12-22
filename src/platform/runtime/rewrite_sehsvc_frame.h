#ifndef FC_REWRITE_SEHSVC_FRAME_H
#define FC_REWRITE_SEHSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_sehsvc.h"
#include "native_sehsvc.h"
#include <stdio.h>

/* Preserve distinct dword requests, including filter validation after
   lookup. A borrowed EBP can point at a different registration frame. */
#ifndef SEHSVC_WORD
typedef struct __attribute__((packed,may_alias)) { uint32_t word; } SehDword;
#define SEHSVC_WORD(p) (((volatile SehDword *)ADDR(p))->word)
#endif
static inline uint32_t sh_word(uint32_t p) {
    uint32_t value=SEHSVC_WORD(p);
    return value;
}
static inline void sh_put(uint32_t p,uint32_t value) {
    SEHSVC_WORD(p)=value;
}
static const FcServiceTrace sh_calls={0};

static inline void sh_call(uint32_t site,void (*child)(void)) {
    fc_service_direct(sh_calls,site,child);
}
/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void sh_method(uint32_t site,uint32_t addr,int cached) {
    fc_service_boundary(sh_calls,site,0);
    uint32_t target=cached?addr:sh_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (!child && (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target)))
        fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
    fc_service_resolved(sh_calls,site,target,child);
}

/* RtlUnwind uses the caller's live return. The installed HLE controls
   its stack effect. Never fabricate a transfer or a native unwind here. */
static inline void sh_service_tail(uint32_t slot) {
    fc_service_boundary(sh_calls,0x483ad4,0);
    uint32_t target=sh_word(slot);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t service=RECOMP_RESOLVE_SITE(target);
    if (service) {
        service();
    } else if (target!=RECOMP_RETADDR &&
               (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))) recomp_itail_miss(target);
    fc_service_boundary(sh_calls,0x483ad4,1);
}

#ifndef FC_SEHSVC_RESUME
#define FC_SEHSVC_RESUME(pc) ((void)0)
#endif
#endif
