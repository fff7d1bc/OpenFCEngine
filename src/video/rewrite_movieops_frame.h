#ifndef FC_REWRITE_MOVIEOPS_FRAME_H
#define FC_REWRITE_MOVIEOPS_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_movieops.h"
#include "native_movieops.h"
#include <stdio.h>

#include "movie.h"

static inline void mv_cmp8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void mv_test8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
#ifndef MOVIEOPS_WORD
typedef struct __attribute__((packed,may_alias)) { uint32_t word; } MovieDword;
#define MOVIEOPS_WORD(p) (((volatile MovieDword *)ADDR(p))->word)
#endif
static inline uint32_t mv_word(uint32_t p) {
    uint32_t value=MOVIEOPS_WORD(p);
    return value;
}
static inline void mv_put(uint32_t p,uint32_t value) {
    MOVIEOPS_WORD(p)=value;
}
static inline uint32_t mv_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void mv_put_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline uint32_t mv_pop(void) {
    uint32_t value=MEM32(g_esp);
    g_esp+=4;
    return value;
}
static inline void mv_push(uint32_t value) {
    g_esp-=4;
    MEM32(g_esp)=value;
}
static inline void mv_drop(uint32_t bytes) {
    player_add(g_esp,bytes);
    g_esp+=bytes;
}
static inline void mv_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void mv_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    mv_push(RECOMP_RETADDR);
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void mv_call(uint32_t site,void (*child)(void)) {
    mv_boundary(site,0);
    mv_dispatch(child,0);
    mv_boundary(site,1);
}
/* Observe the caller before the slot read, then the actual indirect target
   after the saved return. No extra reads or cached device or COM pointers. */
static inline void mv_service(uint32_t site,uint32_t addr) {
    mv_boundary(site,0);
    uint32_t target=mv_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) mv_dispatch(child,target);
    else {
        if (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
    mv_boundary(site,1);
}

/* The installed media probe copies its short path from the stack. The
   first count may be zero. Preserve the post-copy, pre-register witness. */
static inline void mv_copy(uint32_t site,unsigned width) {
    uint32_t n=g_ecx;
    recomp_rep_movs(g_edi,g_esi,n,width,1);
    (void)site;
    g_edi+=width*n;
    g_esi+=width*n;
    g_ecx=0;
}

#endif
