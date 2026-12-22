#ifndef FC_REWRITE_SMALLSVC_FRAME_H
#define FC_REWRITE_SMALLSVC_FRAME_H
#include "native_smallsvc.h"
#include "rewrite_smallsvc.h"
#include "core/abi/rewrite_transfer.h"

static inline uint32_t small_get(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static inline uint32_t small_byte(uint32_t p) {
    uint32_t v=MEM8(p);
    return v;
}
static inline void small_put(uint32_t p,uint32_t v) {
    MEM32(p)=v;
}
static inline void small_set(uint32_t p,uint32_t v) {
    MEM8(p)=(uint8_t)v;
}
static inline void small_child(uint32_t pc,unsigned after) {
    (void)pc;
    (void)after;
}
static inline void small_invoke(void (*child)(void)) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    child();
    g_cur_func=parent;
}

/* Calls through the guest import table consume their own arguments.
   The two reservation attempts in grow use the same cached target. */
static inline void small_import(uint32_t site,uint32_t slot) {
    small_child(site,0);
    uint32_t target=slot?small_get(slot):g_edi;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) {
        small_invoke(child);
    } else g_eax=0;
    small_child(site,1);
}
static inline void small_guest(uint32_t pc,void (*child)(void),unsigned bytes) {
    small_child(pc,0);
    small_invoke(child);
    small_child(pc,1);
    if (bytes) {
        player_add(g_esp,bytes);
        g_esp+=bytes;
    }
}
static inline uint32_t small_pop(void) {
    uint32_t v=MEM32(g_esp);
    g_esp+=4;
    return v;
}
static inline void small_return(void) { g_esp+=4; }
static inline void small_save(void) {
    fc_frame_push(g_ebx);
    fc_frame_push(g_ebp);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
}
static inline void small_restore(void) {
    g_edi=small_pop();
    g_esi=small_pop();
    g_ebp=small_pop();
    g_ebx=small_pop();
    small_return();
}
static inline void small_zero(void) {
    g_eax=0;
    player_test(0);
}
#endif
