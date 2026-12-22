#ifndef FC_PLAYER_FRAME_H
#define FC_PLAYER_FRAME_H
/* Shared private transport for actor fields, nested calls and leaf flags. */
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "rewrite_player.h"

static inline uint32_t player_word(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static inline uint32_t player_byte(uint32_t p) {
    uint32_t v=MEM8(p);
    return v;
}
static inline uint32_t player_signed_byte(uint32_t p) {
    return (player_byte(p)^128u)-128u;
}
static inline uint32_t player_signed_half(uint32_t p) {
    uint32_t v=MEM16(p);
    return (v^0x8000u)-0x8000u;
}
static inline void player_store_half(uint32_t p,uint32_t v) {
    MEM16(p)=(uint16_t)v;
}
static inline void player_store(uint32_t p,uint32_t v) {
    MEM32(p)=v;
}
static inline void player_flags(uint32_t kind,uint32_t a,uint32_t b,uint32_t cf) {
    g_flag_k=kind;
    g_flag_a=a;
    g_flag_b=b;
    g_flag_cf=cf;
}
static inline void player_add(uint32_t a,uint32_t b) {
    player_flags(FK_ADD,a,b,a+b<a);
}
static inline void player_sub(uint32_t a,uint32_t b) {
    player_flags(FK_CMP,a,b,a<b);
}
static inline void player_test(uint32_t value) {
    player_flags(FK_TEST,value,value,0);
}
static inline void player_shift(uint32_t value,uint32_t carry) {
    player_flags(FK_EFLAGS,recomp_flags_pack(value,carry,0,0),0,carry);
}
static inline void player_call(void (*fn)(void),uint32_t at,unsigned count,
                               uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    uint32_t parent=g_cur_func;
    MEM32(at)=RECOMP_RETADDR;
    if (count) MEM32(at+4)=a;
    if (count>=2) MEM32(at+8)=b;
    if (count>=3) MEM32(at+12)=c;
    if (count>=4) MEM32(at+16)=d;
    g_esp=at;
    fn();
    g_cur_func=parent;
    player_add(g_esp,4*count);
    g_esp+=4*count;
}
#endif
