#ifndef FC_REWRITE_RASTERDISPATCH_FRAME_H
#define FC_REWRITE_RASTERDISPATCH_FRAME_H

#define FC_DISPATCH_SETUP 1
#include "rewrite_rastersvc_frame.h"
#include "rewrite_rasterdispatch.h"

/* Enter both direct children through the regular guest adapters. This
   keeps their individual entry observations when only part of the family
   is active. The two patched tails do not introduce a return word. */
#include "recomp_funcs.h"

enum {
    RD_CALL=1, RD_RETURN=2, RD_TAIL=3, RD_CONTROL=4, RD_CPUID=5
};
#define RD_TRACE(kind,site,target) ((void)0)

static inline void rd_leave(uint32_t site) {
    uint32_t target=raster_pop();
    RD_TRACE(RD_RETURN,site,target);
    (void)site;
    (void)target;
}
static inline void rd_call(uint32_t site,uint32_t target,recomp_func_t child) {
    uint32_t caller=g_cur_func;
    raster_push(RECOMP_RETADDR);
    RD_TRACE(RD_CALL,site,target);
    child();
    g_cur_func=caller;
    (void)site;
    (void)target;
}
static inline void rd_indirect(uint32_t site) {
    uint32_t target=site+5+raster_literal(site+1);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) rd_call(site,target,child);
    else {
        if (!(recomp_eh_jump_hook && recomp_eh_jump_hook(target)))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
}
static inline void rd_tail(uint32_t site) {
    uint32_t target=site+5+raster_literal(site+1);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    RD_TRACE(RD_TAIL,site,target);
    if (child) child();
    else if (target!=RECOMP_RETADDR && !(recomp_eh_jump_hook && recomp_eh_jump_hook(target)))
        recomp_itail_miss(target);
    (void)site;
}

static inline void rd_add_flags(uint32_t a,uint32_t b) {
    g_flag_k=FK_ADD;
    g_flag_a=a;
    g_flag_b=b;
    g_flag_cf=a+b<a;
}
static inline void rd_cmp_byte(uint32_t a,uint32_t b) {
    g_flag_k=FK_NARROW(FK_CMP,24);
    g_flag_a=a<<24;
    g_flag_b=b<<24;
    g_flag_cf=g_flag_a<g_flag_b;
}

static inline void rd_control(uint32_t pc,uint32_t address) {
    g_fpu_cw=(uint16_t)raster_half(address);
    RASTER_FP(0,0,0);
    RD_TRACE(RD_CONTROL,pc,pc+6);
    (void)pc;
}
#endif
