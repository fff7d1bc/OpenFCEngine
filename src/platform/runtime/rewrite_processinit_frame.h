#ifndef FC_REWRITE_PROCESSINIT_FRAME_H
#define FC_REWRITE_PROCESSINIT_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_processinit.h"
#include "native_processinit.h"
#include <stdio.h>

/* Observe each table access independently. An exit callback can move
   the lower bound. Read command text as bytes, preserving dirty padding. */
#ifndef PROCESSINIT_WORD
typedef struct __attribute__((packed,may_alias)) { uint32_t word; } ProcessDword;
#define PROCESSINIT_WORD(p) (((volatile ProcessDword *)ADDR(p))->word)
#endif
static inline uint32_t pi_word(uint32_t p) {
    uint32_t value=PROCESSINIT_WORD(p);
    return value;
}
static inline void pi_put(uint32_t p,uint32_t value) {
    PROCESSINIT_WORD(p)=value;
}
static inline uint32_t pi_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void pi_put_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static const FcServiceTrace pi_calls={0};

static inline void pi_call(uint32_t site,void (*child)(void)) {
    fc_service_direct(pi_calls,site,child);
}
/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void pi_method(uint32_t site,uint32_t addr,int cached) {
    fc_service_boundary(pi_calls,site,0);
    uint32_t target=cached?addr:pi_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (!child && (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target)))
        fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
    fc_service_resolved(pi_calls,site,target,child);
}

static inline void pi_service(uint32_t site,uint32_t slot) { pi_method(site,slot,0); }
static inline void pi_callback(uint32_t site) { pi_method(site,g_eax,1); }

#ifndef FC_PROCESSINIT_RESUME
#define FC_PROCESSINIT_RESUME(pc) ((void)0)
#endif
#endif
