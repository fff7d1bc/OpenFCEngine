#ifndef FC_REWRITE_RASTERSVC_FRAME_H
#define FC_REWRITE_RASTERSVC_FRAME_H

#include "recomp_types.h"
#include "native_rastersvc.h"
#include "rewrite_rastersvc.h"
#include "rewrite_raster_layout.h"

/* PC setup chooses a pixel layout once, outside the span kernels. This
   build specializes setup for RGB565. The kernels never issue a guest read of 00511ee0. */
#ifndef FC_RASTERSVC_RGB565
#define FC_RASTERSVC_RGB565 1
#endif
#define RASTER_WIDE FC_RASTERSVC_RGB565
#define RASTER_FP(addr,site,doubled) ((void)0)
#define RASTER_RETURN(site) ((void)0)
#define RASTER_CAPTURE(...) ((void)0)
#define RASTER_PREVIOUS(dest) ((void)0)

/* Self-modified constants are consumed as instruction operands. Setup
   writes are observable as data transfers. The fields may be unaligned. */
static inline uint32_t raster_literal(uint32_t p) {
    uint32_t v;
    memcpy(&v,(const void *)ADDR(p),sizeof v);
    return v;
}
static inline uint32_t raster_read(uint32_t p,unsigned width) {
    uint32_t v=0;
    if (p&(width-1)) memcpy(&v,(const void *)ADDR(p),width);
    else v=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return v;
}
static inline uint32_t raster_word(uint32_t p) { return raster_read(p,4); }
static inline uint32_t raster_half(uint32_t p) { return raster_read(p,2); }
static inline uint32_t raster_byte(uint32_t p) { return raster_read(p,1); }
static inline void raster_store(uint32_t p,uint32_t v,unsigned width) {
    if (width==2) v=(uint16_t)v;
    if (width==1) v=(uint8_t)v;
    if (p&(width-1)) memcpy((void *)ADDR(p),&v,width);
    else if (width==4) MEM32(p)=v;
    else if (width==2) MEM16(p)=(uint16_t)v;
    else MEM8(p)=(uint8_t)v;
}
static inline void raster_put(uint32_t p,uint32_t v) { raster_store(p,v,4); }
static inline uint32_t raster_slot(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static inline void raster_scratch(uint32_t v) {
    MEM32(g_esp)=v;
}
static inline void raster_push(uint32_t v) {
    g_esp-=4;
    raster_scratch(v);
}
static inline uint32_t raster_pop(void) {
    uint32_t v=raster_slot(g_esp);
    g_esp+=4;
    return v;
}

static inline void raster_compare(uint32_t a,uint32_t b) {
    g_flag_k=FK_CMP;
    g_flag_a=a;
    g_flag_b=b;
    g_flag_cf=a<b;
}
static inline void raster_test(uint32_t value) {
    g_flag_k=FK_TEST;
    g_flag_a=g_flag_b=value;
    g_flag_cf=0;
}
static inline void raster_dec(uint32_t old,unsigned carry) {
    g_flag_k=FK_DEC;
    g_flag_a=old;
    g_flag_b=1;
    g_flag_cf=carry;
}
static inline int raster_positive(void) {
    uint32_t flags=recomp_eflags(g_flag_k,g_flag_a,g_flag_b,g_flag_cf,1);
    return !(flags&0x40u)&&(((flags>>7)^(flags>>11))&1u)==0;
}

/* The guest runtime offers a conventional stack and an optional ring.
   Use its explicit entry points. Generated-code shortcuts may refer to
   locals that do not exist in native routines. */
#ifdef RECOMP_X87_RING
#define raster_st(n) g_stp[(n)]
static inline void raster_fp_push(double v) { fp_push_ring(v,0); }
static inline void raster_fp_pop(void) { (void)fp_pop_ring(); }
#else
#define raster_st(n) g_st[(n)]
static inline void raster_fp_push(double v) { fp_push_impl(g_st,&g_fp_top,v); }
static inline void raster_fp_pop(void) { (void)fp_pop_impl(g_st,&g_fp_top); }
#endif
static inline void raster_load_int(uint32_t addr,uint32_t value) {
    (void)addr;
    raster_fp_push((double)(int32_t)value);
    RASTER_FP(addr,0,0);
}
static inline void raster_edge_start(uint32_t p) {
    raster_load_int(p,raster_word(p));
}
static inline void raster_fp_dup(void) {
    double value=raster_st(0);
    raster_fp_push(value);
    RASTER_FP(0,0,0);
}
static inline void raster_swap(unsigned n) {
    double first=raster_st(0);
    int64_t shadow=g_st_i64[0];
    raster_st(0)=raster_st(n);
    g_st_i64[0]=g_st_i64[n];
    raster_st(n)=first;
    g_st_i64[n]=shadow;
    RASTER_FP(0,0,0);
}
/* The retail software pipeline does intermediate arithmetic at the
   precision requested by its x87 control word. The private translated
   renderer used host doubles even on the single-precision setup path.
   Keep the guest-visible control, integer conversion and FP stack intact
   in either case. The paired PC fixtures cover the retail behavior. */
#ifndef FC_RASTER_SPAN64
#define FC_RASTER_SPAN64 1
#endif
static inline double raster_intermediate(double value) {
#if FC_RASTER_SPAN64
    return value;
#else
    return fc_raster_precision(value,g_fpu_cw);
#endif
}
static inline void raster_fp_result(double value,uint32_t source) {
    (void)source;
    raster_st(0)=raster_intermediate(value);
    RASTER_FP(source,0,0);
}
static inline double raster_slope(uint32_t p) {
    uint32_t v=raster_word(p);
    float slope;
    memcpy(&slope,&v,sizeof slope);
    return (double)slope;
}
static inline void raster_edge_step(uint32_t p) {
    double slope=raster_slope(p+8);
    raster_fp_result(raster_st(0)+slope,p+8);
}
static inline void raster_edge_skip(uint32_t p) {
    double slope=raster_slope(p+8);
    raster_fp_result(raster_st(0)*slope,p+8);
    raster_st(2)=raster_intermediate(raster_st(2)+raster_st(0));
    raster_fp_pop();
    RASTER_FP(0,0,0);
}
static inline void raster_round(int pop) {
    raster_scratch(fc_raster_integer(raster_st(0),g_fpu_cw));
    if (pop) raster_fp_pop();
    RASTER_FP(g_esp,0,0);
}

/* Each clipped attribute advances by slope * distance. Round separately
   through the guest scratch word, leaving the distance on ST(0). */
static inline void raster_scale_lane(uint32_t gradient) {
#if defined(RECOMP_X87_RING)
    raster_edge_start(gradient);
    raster_fp_result(raster_st(0)*raster_st(1),0);
    raster_round(1);
#else
    double slope=(int32_t)raster_word(gradient);
    double scaled=raster_intermediate(slope*raster_st(0));
    raster_scratch(fc_raster_integer(scaled,g_fpu_cw));
    /* On the eight-slot stack a temporary push followed by a pop
       preserves slots 0..6 and clears both copies of the last slot. */
    raster_st(7)=0.0;
    g_st_i64[7]=0;
#endif
}

/* Vertical clipping starts at the edge's U and V. Horizontal clipping
   advances the running pair. A starting value may alias the scratch
   word, so read each one after its own correction has been stored. */
static inline void raster_interpolate_uv(uint32_t gradient,int vertical) {
    raster_scale_lane(gradient);
    if (vertical) g_esi=raster_word(g_ebx+FC_EDGE_U);
    g_esi+=raster_slot(g_esp);
    raster_scale_lane(gradient+4);
    if (vertical) g_ebp=raster_word(g_ebx+FC_EDGE_V);
    g_ebp+=raster_slot(g_esp);
}

static inline void raster_discard(uint32_t pc) {
    (void)pc;
    raster_fp_pop();
    RASTER_FP(0,pc,dropped);
}
#endif
