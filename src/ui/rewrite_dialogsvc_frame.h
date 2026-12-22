#ifndef FC_REWRITE_DIALOGSVC_FRAME_H
#define FC_REWRITE_DIALOGSVC_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_dialogsvc.h"
#include "native_dialogsvc.h"
#include <stdio.h>
static inline void dg_test8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
#ifndef DIALOGSVC_WORD
typedef struct __attribute__((packed,may_alias)) { uint32_t word; } DialogDword;
#define DIALOGSVC_WORD(p) (((volatile DialogDword *)ADDR(p))->word)
#endif
static inline uint32_t dg_word(uint32_t p) {
    uint32_t value=DIALOGSVC_WORD(p);
    return value;
}
static inline void dg_put(uint32_t p,uint32_t value) {
    DIALOGSVC_WORD(p)=value;
}
static inline uint32_t dg_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void dg_put_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline uint32_t dg_pop(void) {
    uint32_t value=MEM32(g_esp);
    g_esp+=4;
    return value;
}
static inline void dg_push(uint32_t value) {
    g_esp-=4;
    MEM32(g_esp)=value;
}
static inline void dg_drop(uint32_t bytes) {
    player_add(g_esp,bytes);
    g_esp+=bytes;
}
static inline void dg_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void dg_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    dg_push(RECOMP_RETADDR);
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void dg_call(uint32_t site,void (*child)(void)) {
    dg_boundary(site,0);
    dg_dispatch(child,0);
    dg_boundary(site,1);
}
/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void dg_method(uint32_t site,uint32_t addr,int cached) {
    dg_boundary(site,0);
    uint32_t target=cached?addr:dg_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) dg_dispatch(child,target);
    else {
        if (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
    dg_boundary(site,1);
}

static inline void dg_service(uint32_t site,uint32_t slot) { dg_method(site,slot,0); }
static inline void dg_cached(uint32_t site,uint32_t target) { dg_method(site,target,1); }

static inline void dg_reserve(uint32_t bytes) {
    player_sub(g_esp,bytes);
    g_esp-=bytes;
}
static inline void dg_pause_tail(uint32_t target) {
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) child();
    else if (target!=RECOMP_RETADDR && (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target)))
        recomp_itail_miss(target);
}

#ifndef FC_DIALOGSVC_RESUME
#define FC_DIALOGSVC_RESUME(pc) ((void)0)
#endif
#endif
