#ifndef FC_REWRITE_SPANSVC_FRAME_H
#define FC_REWRITE_SPANSVC_FRAME_H
#include "native_spansvc.h"
#include "rewrite_spansvc.h"
#include "core/abi/rewrite_transfer.h"
#include <string.h>

enum {
    SPAN_INV=0x499b08, SPAN_PITCH=0x511f98, SPAN_FRAME=0x511dc4,
    SPAN_WIDE=0x511ee0, SPAN_LIMIT=0x49fb70,
    SPAN_PAL4=0x499b64, SPAN_TEX4=0x499b60, SPAN_DU4=0x499ad4, SPAN_DV4=0x499b58,
    SPAN_PAL8=0x499ae8, SPAN_TEX8=0x499b04, SPAN_DU8=0x499b44, SPAN_DV8=0x499ae4
};
#define SPAN_AT(pc) ((void)0)

/* Historical vertex packets and pairs of pixels may be unaligned. Keep
   each operand intact for observers, with no second read after a write. */
static inline uint32_t span_load(uint32_t p,unsigned width) {
    uint32_t v=0;
    memcpy(&v,(const void*)ADDR(p),width);
    return v;
}
static inline uint32_t span_word(uint32_t p) { return span_load(p,4); }
static inline uint32_t span_half(uint32_t p) { return span_load(p,2); }
static inline uint32_t span_i16(uint32_t p) { return fc_frame_signed16(span_half(p)); }
static inline uint32_t span_byte(uint32_t p) { return span_load(p,1); }
static inline void span_put(uint32_t p,uint32_t v,unsigned width) {
    memcpy((void*)ADDR(p),&v,width);
}
static inline void span_store(uint32_t p,uint32_t v) { span_put(p,v,4); }
static inline void span_pixel(uint32_t p,uint32_t v) { span_put(p,v,2); }

static inline void span_test16(uint32_t a) { fc_frame_test16(a,a); }
static inline void span_shl(uint32_t value,unsigned n) {
    uint32_t carry=(value>>(32-n))&1,of=n==1?carry^((value<<n)>>31):0;
    player_flags(FK_EFLAGS,recomp_flags_pack(value<<n,carry,0,of),0,carry);
}
static inline void span_dec(uint32_t value,unsigned carry) {
    player_flags(FK_DEC,value,1,carry);
}
static inline void span_saved_frame(uint32_t sp) {
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
}
static inline void span_leave_frame(uint32_t sp) {
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}
static inline void polygon_open(unsigned bytes) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    g_esp=sp-bytes;
    MEM32(g_esp)=g_edi;
    MEM32(g_esp+4)=g_esi;
    MEM32(g_esp+8)=g_ebx;
}
static inline void polygon_close(void) {
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebx=MEM32(g_esp+8);
    g_esp=g_ebp+8;
    g_ebp=MEM32(g_ebp);
}
static inline uint32_t polygon_x(uint32_t packet,uint32_t i) {
    return span_half(packet+40+4*i)<<16;
}
static inline uint32_t polygon_y(uint32_t packet,uint32_t i) {
    return span_i16(packet+42+4*i);
}
static inline uint32_t polygon_min(uint32_t a,uint32_t b) {
    return (int32_t)a<(int32_t)b?a:b;
}
static inline void polygon_skip_top(uint32_t start,uint32_t end) {
    uint32_t stop=polygon_min(end,0);
    g_eax=stop-start;
    player_sub(stop,start);
}
static inline void polygon_wrap_index(uint32_t index,uint32_t last) {
    g_eax=last;
    if ((int32_t)index>(int32_t)last) index=0;
    player_test(index);
    g_ecx=(int32_t)index<0?last:index;
}
/* Slopes round the high half to units of eight *after* truncating
   the product. Several continuations also observe the unrounded step. */
static inline void polygon_step(uint32_t delta,uint32_t reciprocal) {
    g_edx=4*fc_span_high_product(delta,reciprocal);
    g_eax=(g_edx+4)&~7u;
    fc_frame_test8(g_eax,g_eax);
}

/* PUSHAD leaves the pre-push ESP between EBP and EBX in the stack image.
   POPAD skips that slot. All eight words remain live in caller scratch. */
static inline void span_full_save(uint32_t sp,uint32_t saved_b) {
    MEM32(sp-48)=g_edi;
    MEM32(sp-44)=g_esi;
    MEM32(sp-40)=sp-4;
    MEM32(sp-36)=sp-16;
    MEM32(sp-32)=saved_b;
    MEM32(sp-28)=g_edx;
    MEM32(sp-24)=g_ecx;
    MEM32(sp-20)=g_eax;
}
#endif
