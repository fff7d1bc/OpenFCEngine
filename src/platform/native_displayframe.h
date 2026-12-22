#ifndef FC_NATIVE_DISPLAYFRAME_H
#define FC_NATIVE_DISPLAYFRAME_H
#include <stdint.h>

/* A mode number selects a 20-byte record. Unlike the client rectangle,
   the centered full-screen rectangle includes its last pixel. */
static inline uint32_t df_align_window(uint32_t edge,uint32_t client_x) {
    return edge+4-(client_x&3u);
}
static inline uint32_t df_classic_style(uint32_t current) {
    return (current&0x7f30ffffu)|0x00ca0000u;
}
static inline uint32_t df_outer_extent(uint32_t wanted,uint32_t client) {
    return wanted*2u-client-1;
}
static inline uint32_t df_source(uint32_t base,uint32_t pitch,uint32_t x,uint32_t y) {
    return base+y*pitch+2*x;
}
static inline uint32_t df_stride(int linear) {
    return linear?512u:2048u;
}
static inline uint32_t df_page(uint32_t page,int linear) {
    if (linear) return page<<17;
    return ((page>>2)<<19)+((page&3)<<9);
}
static inline uint32_t df_index(uint32_t bits,uint32_t column,uint32_t sample) {
    if (bits!=4) return sample;
    return (sample>>((column&1)?0:4))&15;
}
/* Convert 1555 to the software renderer's 4444. Four-bit lookups truncate.
   Other inputs bias odd channels on alternating pixels, except at 31. */
static inline uint32_t df_channel(uint32_t c,unsigned round) {
    c&=31;
    return (c+(c<31?round:0))>>1;
}
static inline uint32_t df_software_color(uint32_t color,uint32_t bits,unsigned odd) {
    if (color==0) return 0;
    uint32_t opacity=color&0x8000?8:15;
    uint32_t br=bits!=4 && odd,green=bits!=4 && !odd;
    return opacity<<12 | df_channel(color>>10,br)<<8 |
           df_channel(color>>5,green)<<4 | df_channel(color,br);
}
static inline uint32_t df_palette_color(uint32_t color) {
    /* Index zero is already handled by the lookup. Preserve a nonzero
       selected index even when its RGB channels are all zero. */
    return (color^0x8000u)|((color&0x7fffu)==0);
}
#endif
