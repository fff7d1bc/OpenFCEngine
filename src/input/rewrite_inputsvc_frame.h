#ifndef FC_REWRITE_INPUTSVC_FRAME_H
#define FC_REWRITE_INPUTSVC_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_inputsvc.h"
#ifndef FC_INPUTSVC_DESKTOP
#define FC_INPUTSVC_DESKTOP 1
#endif
#if FC_INPUTSVC_DESKTOP
#include "platform/rewrite_desktop.h"
#endif

/* Descriptors and binding pointers may be unaligned or refer to the
   caller's guest stack. Keep each field as a single original access. */
typedef struct __attribute__((packed,may_alias)) { uint32_t value; } InputDword;
#ifndef FC_INPUTSVC_WORD
#define FC_INPUTSVC_WORD(p) (((volatile InputDword *)ADDR(p))->value)
#endif
static inline uint32_t ip_word(uint32_t p) {
    uint32_t v=FC_INPUTSVC_WORD(p);
    return v;
}
static inline uint32_t ip_byte(uint32_t p) {
    uint32_t v=MEM8(p);
    return v;
}
static inline void ip_store(uint32_t p,uint32_t v) {
    FC_INPUTSVC_WORD(p)=v;
}
static inline void ip_store8(uint32_t p,uint32_t v) {
    MEM8(p)=(uint8_t)v;
}
static inline void ip_store16(uint32_t p,uint32_t v) {
    MEM16(p)=(uint16_t)v;
}
static inline uint32_t ip_low(uint32_t v,uint32_t b) {
    return (v&0xffffff00u)|(b&255u);
}
static inline void ip_byte_flags(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void ip_push(uint32_t v) {
    g_esp-=4;
    MEM32(g_esp)=v;
}
static inline uint32_t ip_pop(void) {
    uint32_t value=MEM32(g_esp);
    g_esp+=4;
    return value;
}
static inline void ip_drop(unsigned bytes) {
    if (bytes) {
        player_add(g_esp,bytes);
        g_esp+=bytes;
    }
}
static inline void ip_boundary(uint32_t site,unsigned after) {
    (void)site; (void)after;
}
static inline void ip_dispatch(void (*child)(void),uint32_t target) {
    uint32_t owner=g_cur_func;
    ip_push(RECOMP_RETADDR);
    (void)target;
    child();
    g_cur_func=owner;
}
static inline void ip_call(uint32_t site,void (*child)(void),unsigned cleanup) {
    ip_boundary(site,0);
    ip_dispatch(child,0);
    ip_boundary(site,1);
    ip_drop(cleanup);
}
/* Every COM method and system call uses stdcall. The two register-indirect
   debug calls share ESI even if a nested call has changed the import slot. */
static inline void ip_service(uint32_t site,uint32_t slot) {
    ip_boundary(site,0);
    uint32_t target=(site==0x4126d7 || site==0x4126f6)?g_esi:ip_word(slot);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) ip_dispatch(child,target);
    else {
        /* No return word was pushed on a resolver miss. */
        if (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
    ip_boundary(site,1);
}
#endif
