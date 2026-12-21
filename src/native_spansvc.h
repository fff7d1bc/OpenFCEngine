#ifndef FC_NATIVE_SPANSVC_H
#define FC_NATIVE_SPANSVC_H
#include <stdint.h>

/* The legacy "wide" layout uses five effective bits per channel.
   Bit five is a blend marker in texture data. */
typedef struct { uint32_t r,g,b; } FcSpanRgb;
static inline FcSpanRgb fc_span_rgb(uint32_t r,uint32_t g,uint32_t b) {
    return (FcSpanRgb){r,g,b};
}
static inline uint32_t fc_span_pack(FcSpanRgb c,unsigned wide) {
    return (c.r<<(wide?11:10))|(c.g<<(wide?6:5))|c.b;
}
static inline FcSpanRgb fc_span_unpack(uint32_t p,unsigned wide) {
    return fc_span_rgb((p>>(wide?11:10))&31,(p>>(wide?6:5))&31,p&31);
}
static inline uint32_t fc_span_saturate(uint32_t channel) {
    return (int32_t)channel<0?0:channel>31?31:channel;
}
static inline FcSpanRgb fc_span_limit(FcSpanRgb c) {
    return fc_span_rgb(fc_span_saturate(c.r),fc_span_saturate(c.g),fc_span_saturate(c.b));
}
static inline FcSpanRgb fc_span_sum(FcSpanRgb a,FcSpanRgb b) {
    return fc_span_rgb(a.r+b.r,a.g+b.g,a.b+b.b);
}
static inline FcSpanRgb fc_span_delta(FcSpanRgb a,FcSpanRgb b) {
    return fc_span_rgb(a.r-b.r,a.g-b.g,a.b-b.b);
}
static inline FcSpanRgb fc_span_scale(FcSpanRgb a,FcSpanRgb factors,unsigned shift) {
    return fc_span_rgb((a.r*factors.r)>>shift,(a.g*factors.g)>>shift,(a.b*factors.b)>>shift);
}
static inline uint32_t fc_span_mix(uint32_t a,uint32_t b,unsigned wide) {
    /* Independent carry lanes keep the two low bits of the two channels
       neighboring green out of the half-intensity result. */
    uint32_t rb=wide?0xf81f:0x7c1f,green=wide?0x07c0:0x03e0;
    return ((((a&rb)+(b&rb))>>1)&rb)|((((a&green)+(b&green))>>1)&green);
}
static inline uint32_t fc_span_separate(uint32_t p,unsigned wide) {
    return wide? (p&0xf81f)|((p&0x07c0)<<16) : (p&0x7c1f)|((p&0x03e0)<<15);
}
static inline uint32_t fc_span_change(uint32_t old,FcSpanRgb change,unsigned subtract,unsigned wide) {
    FcSpanRgb bg=fc_span_unpack(old,wide);
    FcSpanRgb sum=subtract?fc_span_delta(bg,change):fc_span_sum(bg,change);
    return fc_span_pack(fc_span_limit(sum),wide);
}

/* Coordinate extraction uses wrapping 32-bit fixed point. Only the lit
   indexer retains both extra high bits of U when ORing the texture row. */
static inline uint32_t fc_span_uv(uint32_t u,uint32_t v,int lit) {
    return ((v>>14)&0xff00)|((u>>22)&(lit?1023:255));
}
static inline uint32_t fc_span_nibble_addr(uint32_t u,uint32_t v) {
    return ((v>>15)&0x7f80)|((u>>23)&127);
}
static inline uint32_t fc_span_index(uint32_t octet,uint32_t u) {
    return (octet>>((u&0x400000)?0:4))&15;
}

static inline uint32_t fc_span_high_product(uint32_t a,uint32_t b) {
    return (uint32_t)(((int64_t)(int32_t)a*(int32_t)b)>>32);
}
static inline uint32_t fc_span_weight(uint32_t delta,uint32_t reciprocal) {
    return (4*fc_span_high_product(delta,reciprocal)+4)&~7u;
}
static inline uint32_t fc_span_slope(uint32_t delta,uint32_t reciprocal) {
    /* First take the signed high half of the 16.16 product. Rounding
       comes after that truncation, including for descending edges. */
    return fc_span_weight(delta<<16,reciprocal);
}
static inline uint32_t fc_span_al(uint32_t reg,uint32_t low) {
    return (reg&0xffffff00u)|(low&255u);
}
#endif
