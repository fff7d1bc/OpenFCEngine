#ifndef FC_NATIVE_RASTERSVC_H
#define FC_NATIVE_RASTERSVC_H

#include <stdint.h>

/* Two 8.8 coordinates share one word. Advancing U can carry into V. */
static inline uint32_t fc_raster_uv(uint32_t u,uint32_t v) {
    return ((u>>8)&0xffffu)|((v&0xffff00u)<<8);
}
static inline uint32_t fc_raster_index(uint32_t uv) {
    return ((uv>>16)&0xff00u)|((uv>>8)&255u);
}
static inline uint32_t fc_raster_pair(uint32_t low,uint32_t high) {
    return (low&65535u)|(high<<16);
}
typedef struct { uint32_t fraction,bank,carry; } FcRasterShade;
static inline FcRasterShade fc_raster_shade(uint32_t phase,uint32_t bank,
                                            uint32_t delta,uint32_t bank_delta) {
    uint32_t next=phase+delta,carry=next<phase;
    return (FcRasterShade){next,(bank+bank_delta+carry)&255u,carry};
}

typedef struct { uint32_t blue,green,red; } FcRasterChannels;

/* In 565 the additive paths use the upper five green bits. Only the
   marker-driven half mix treats green as a full six-bit channel. */
static inline FcRasterChannels fc_raster_split(uint32_t color,unsigned wide) {
    unsigned green=wide?6:5;
    return (FcRasterChannels){color&31u,(color>>green)&31u,(color>>(green+5))&31u};
}
static inline uint32_t fc_raster_pack(FcRasterChannels rgb,unsigned wide) {
    return rgb.blue|((rgb.green|(rgb.red<<5))<<(wide?6:5));
}
static inline uint32_t fc_raster_saturate(uint32_t base,uint32_t gain,unsigned subtract) {
    if (subtract) return gain>base?0u:base-gain;
    return base+gain>31?31u:base+gain;
}
static inline uint32_t fc_raster_combine(uint32_t destination,FcRasterChannels gain,
                                         unsigned wide,unsigned subtract) {
    FcRasterChannels rgb=fc_raster_split(destination,wide);
    rgb.red=fc_raster_saturate(rgb.red,gain.red,subtract);
    rgb.green=fc_raster_saturate(rgb.green,gain.green,subtract);
    rgb.blue=fc_raster_saturate(rgb.blue,gain.blue,subtract);
    return fc_raster_pack(rgb,wide);
}
static inline int fc_raster_mixed(uint32_t source,unsigned wide) {
    return (source&(wide?32u:0x8000u))!=0;
}

/* Add the interpolated light to a contiguous row of RGB565 pixels.
   The red step occupies the high word. The low word must be zero. */
void fc_raster_add_rgb565(uint8_t *pixels,uint32_t count,uint32_t gb,uint32_t red,
                          uint32_t gb_step,uint32_t red_step);
uint32_t fc_raster_half(uint32_t source,uint32_t destination,unsigned wide);
double fc_raster_precision(double value,uint16_t control);
uint32_t fc_raster_integer(double value,uint16_t control);

#endif
