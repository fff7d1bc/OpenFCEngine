#ifndef FC_REWRITE_LOCALSVC_FRAME_H
#define FC_REWRITE_LOCALSVC_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_localsvc.h"
#include "native_localsvc.h"
#include <stdio.h>
static inline void ls_test8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
#ifndef LOCALSVC_WORD
typedef struct __attribute__((packed,may_alias)) { uint32_t word; } LocalSessionDword;
#define LOCALSVC_WORD(p) (((volatile LocalSessionDword *)ADDR(p))->word)
#endif
static inline uint32_t ls_word(uint32_t p) {
    uint32_t value=LOCALSVC_WORD(p);
    return value;
}
static inline void ls_put(uint32_t p,uint32_t value) {
    LOCALSVC_WORD(p)=value;
}
static inline uint32_t ls_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void ls_put_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline uint32_t ls_pop(void) {
    uint32_t value=MEM32(g_esp);
    g_esp+=4;
    return value;
}
static inline void ls_push(uint32_t value) {
    g_esp-=4;
    MEM32(g_esp)=value;
}
static inline void ls_drop(uint32_t bytes) {
    player_add(g_esp,bytes);
    g_esp+=bytes;
}
static inline void ls_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void ls_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    ls_push(RECOMP_RETADDR);
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void ls_call(uint32_t site,void (*child)(void)) {
    ls_boundary(site,0);
    ls_dispatch(child,0);
    ls_boundary(site,1);
}
/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void ls_method(uint32_t site,uint32_t addr,int cached) {
    ls_boundary(site,0);
    uint32_t target=cached?addr:ls_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) ls_dispatch(child,target);
    else {
        if (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
    ls_boundary(site,1);
}

static inline void ls_service(uint32_t site,uint32_t slot) { ls_method(site,slot,0); }
static inline void ls_cached(uint32_t site,uint32_t target) { ls_method(site,target,1); }

static inline void ls_reserve(uint32_t bytes) {
    player_sub(g_esp,bytes);
    g_esp-=bytes;
}
static inline void ls_cmp8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void ls_and(uint32_t a,uint32_t mask) {
    player_flags(FK_TEST,a,mask,0);
}
static inline void ls_increment(uint32_t value) {
    player_flags(FK_INC,value,1,g_flag_cf);
}
#ifndef FC_LOCALSVC_RESUME
#define FC_LOCALSVC_RESUME(pc) ((void)0)
#endif
#endif
