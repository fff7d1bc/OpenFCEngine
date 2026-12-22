#ifndef FC_REWRITE_MATHINIT_FRAME_H
#define FC_REWRITE_MATHINIT_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_mathinit.h"
#include "native_mathinit.h"
#include <string.h>
#include <stdio.h>

static inline uint32_t mi_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline void mi_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}

/* The probe reads one double. The observer publishes low and
   high words in that order using the captured bytes, never by rereading. */
static inline void mi_observe_double(uint32_t p,double value,unsigned write) {
    (void)p; (void)value; (void)write;
}
#ifndef FC_MATHINIT_DOUBLE
#define FC_MATHINIT_DOUBLE(p) ((void *)ADDR(p))
#endif
static inline double mi_constant(uint32_t p) {
    double value;
    memcpy(&value,FC_MATHINIT_DOUBLE(p),sizeof value);
    mi_observe_double(p,value,0);
    return value;
}
/* The guest stack is dword aligned, not necessarily qword aligned. */
static inline double mi_load(uint32_t p) {
    double value;
    memcpy(&value,(const void *)ADDR(p),sizeof value);
    return value;
}
static inline void mi_save(uint32_t p,double value) {
    memcpy((void *)ADDR(p),&value,sizeof value);
}
static inline void mi_push(uint32_t value) {
    g_esp-=4;
    MEM32(g_esp)=value;
}
static inline void mi_drop(uint32_t bytes) {
    player_add(g_esp,bytes);
    g_esp+=bytes;
}
static inline void mi_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void mi_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    mi_push(RECOMP_RETADDR);
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void mi_call(uint32_t site,void (*child)(void)) {
    mi_boundary(site,0);
    mi_dispatch(child,0);
    mi_boundary(site,1);
}
/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void mi_method(uint32_t site,uint32_t addr,int cached) {
    mi_boundary(site,0);
    uint32_t target=cached?addr:mi_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) mi_dispatch(child,target);
    else {
        if (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
    mi_boundary(site,1);
}

/* This transport keeps the same stack sidecars and ring semantics as
   other guest floating-point users. Reconstruct physical TOP after pop
   from the live depth, including callers which keep entries resident. */
#ifdef RECOMP_X87_RING
static inline unsigned mi_top(void) { return (unsigned)(g_stp-g_stbuf)&7u; }
static inline void mi_fp_push(double value) { fp_push_ring(value,0); }
static inline double mi_fp_pop(void) { return fp_pop_ring(); }
#else
static inline unsigned mi_top(void) { return (0u-(unsigned)g_fp_top)&7u; }
static inline void mi_fp_push(double value) { fp_push_impl(g_st,&g_fp_top,value); }
static inline double mi_fp_pop(void) { return fp_pop_impl(g_st,&g_fp_top); }
#endif
#endif
