#ifndef FC_REWRITE_DRAWPACKET_FRAME_H
#define FC_REWRITE_DRAWPACKET_FRAME_H
#include "native_drawpacket.h"
#include "rendering/rewrite_draw_layout.h"
#include "rewrite_raster_layout.h"
#include "rewrite_drawpacket.h"
#include "gameplay/player/rewrite_player_frame.h"

enum {
    DP_XY=FC_DRAW_XY, DP_UV=FC_DRAW_UV, DP_COLOUR=FC_DRAW_COLOUR, DP_SIZE=FC_DRAW_PACKET_BYTES,
    DP_BUCKETS=0x499ad0, DP_COUNT=0x499af4, DP_RECIP=0x499b08,
    DP_RECORDS=FC_DRAW_RECORDS, DP_ROTATION=0x499b24, DP_CURSOR=FC_DRAW_CURSOR,
    DP_VERTICES=FC_RASTER_VERTICES, DP_UV_SCALE=0x4845f0,
    DP_WIDTH=0x49fb70, DP_HEIGHT=0x49fb74, DP_SCALE=0x511e58, DP_WIDE=0x511ee0,
    DP_FRAME=0x511dc4, DP_PIXELS=0x511f64, DP_PITCH=0x511f98,
    DP_VIEW=0x511d20, DP_SPLIT=0x511f54, DP_PLAYERS=0x511f50, DP_ROLE=0x511fa0
};
#define DP_AT(pc) ((void)0)
/* Keep guest stack operations separate. Packet and colour operands retain
   their full original widths even for unaligned surfaces. */
static inline uint32_t dp_get(uint32_t p,unsigned width) {
    uint32_t value=0;
    memcpy(&value,(const void *)ADDR(p),width);
    return value;
}
static inline uint32_t dp_word(uint32_t p) { return dp_get(p,4); }
static inline uint32_t dp_half(uint32_t p) { return dp_get(p,2); }
static inline uint32_t dp_i16(uint32_t p) { return (uint32_t)(int16_t)dp_half(p); }
static inline uint32_t dp_byte(uint32_t p) { return dp_get(p,1); }
static inline void dp_put(uint32_t p,uint32_t value,unsigned width) {
    memcpy((void *)ADDR(p),&value,width);
}
static inline void dp_store(uint32_t p,uint32_t value) { dp_put(p,value,4); }
static inline void dp_store16(uint32_t p,uint32_t value) { dp_put(p,value,2); }
static inline void dp_store8(uint32_t p,uint32_t value) { dp_put(p,value,1); }
static inline void dp_test8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void dp_cmp8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void dp_shl(uint32_t a,unsigned bits) {
    uint32_t c=(a>>(32-bits))&1,ov=bits==1?c^((a<<bits)>>31):0;
    player_flags(FK_EFLAGS,recomp_flags_pack(a<<bits,c,0,ov),0,c);
}
static inline void dp_sar(uint32_t a,unsigned bits) {
    player_shift(fc_dp_asr(a,bits),(a>>(bits-1))&1);
}
static inline void dp_dec(uint32_t a,uint32_t carry) {
    player_flags(FK_DEC,a,1,carry);
}
static inline void dp_save(uint32_t top) {
    MEM32(top-4)=g_ebx;
    MEM32(top-8)=g_ebp;
    MEM32(top-12)=g_esi;
    MEM32(top-16)=g_edi;
    g_esp=top-16;
}
static inline void dp_load(uint32_t top) {
    g_edi=MEM32(top-16);
    g_esi=MEM32(top-12);
    g_ebp=MEM32(top-8);
    g_ebx=MEM32(top-4);
}
static inline void dp_child(uint32_t pc,recomp_func_t work,uint32_t args,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=args;
    (void)pc;
    MEM32(args-4)=RECOMP_RETADDR;
    g_esp=args-4;
    work();
    g_cur_func=parent;
    if (pop) {
        player_add(g_esp,pop*4);
        g_esp+=pop*4;
    }
}
/* Arguments are listed in cdecl order. Use dp_child for labels where
   one argument was pushed before the saved continuation. */
#define DP_INVOKE(frame,site,work,...) do { \
    const uint32_t dp_args[]={__VA_ARGS__}; \
    const unsigned dp_n=(unsigned)(sizeof dp_args/sizeof dp_args[0]); \
    const uint32_t dp_first=(frame)-4*dp_n; \
    for (unsigned dp_i=dp_n;dp_i;--dp_i) MEM32(dp_first+4*(dp_i-1))=dp_args[dp_i-1]; \
    dp_child((site),(work),dp_first,dp_n); \
} while (0)
static inline void dp_unknown(uint32_t target) {
    RECOMP_ICALL_TRACE(target);
    recomp_func_t fn=RECOMP_RESOLVE_SITE(target);
    if (fn) fn();
    else if (target!=RECOMP_RETADDR && (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target)))
        recomp_itail_miss(target);
}
#endif
