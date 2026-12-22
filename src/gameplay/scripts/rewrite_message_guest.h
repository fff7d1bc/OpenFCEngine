/* Cdecl bridge shared by command handlers and startup. In the Linux
 * fixtures every access is checked by the sparse memory implementation.
 * In an instrumented build the observer sees the same post-store value. */
#ifndef FC_REWRITE_MESSAGE_GUEST_H
#define FC_REWRITE_MESSAGE_GUEST_H
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "rewrite_messages.h"
#include "rewrite_message_layout.h"

static inline uint32_t msg_read(uint32_t p,unsigned width) {
    uint32_t v=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return v;
}

static inline void msg_write(uint32_t site,uint32_t p,unsigned width,uint32_t value) {
    (void)site;
    if (width==4) MEM32(p)=value;
    else if (width==2) MEM16(p)=value=(uint16_t)value;
    else MEM8(p)=value=(uint8_t)value;
}

static inline void msg_flags(uint32_t kind,uint32_t a,uint32_t b,uint32_t carry) {
    g_flag_k=kind;
    g_flag_a=a;
    g_flag_b=b;
    g_flag_cf=carry;
}

static inline void msg_call(uint32_t site,recomp_func_t fn) {
    uint32_t caller=g_cur_func;
    (void)site;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    fn();
    g_cur_func=caller;
}
#endif
