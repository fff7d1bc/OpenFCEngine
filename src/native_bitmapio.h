#ifndef FC_NATIVE_BITMAPIO_H
#define FC_NATIVE_BITMAPIO_H
#include <stdint.h>

/* PC image layout and arithmetic. Offsets and row-size products wrap
   as 32-bit quantities. No dimensions are rounded up before computing
   the source byte count. */
enum {
    BIO_FILE_HEADER=14, BIO_INFO_HEADER=40, BIO_ORIGIN=54,
    BIO_DESC_SIZE=108, BIO_EFFECT_SIZE=100, BIO_RECORD_SIZE=44,
    BIO_SURFACE=12, BIO_WIDTH=24, BIO_HEIGHT=28, BIO_PITCH=32, BIO_BPP=36,
    BIO_KEY=40, BIO_KEY_SOURCE=42,
    BIO_WAIT=0x1000000, BIO_DEST_KEY=0x2000, BIO_SOURCE_KEY=0x8000
};
static inline uint32_t bio_surface_caps(uint32_t selector) {
    return (uint8_t)selector==1 ? 0x840u : 0x40u;
}
static inline uint32_t bio_source_bytes(uint32_t width,uint32_t bits) {
    return width*((uint16_t)bits/8u);
}
static inline uint32_t bio_padding(uint32_t bytes) {
    /* Negative signed remainders produce a pad of five to seven bytes. */
    int32_t remainder=(int32_t)bytes%4;
    return remainder ? (uint32_t)(4-remainder) : 0u;
}
static inline uint32_t bio_trailing(uint32_t total,uint32_t offset,uint32_t row,
                                    uint32_t pad,uint32_t lines) {
    return total-offset-(row+pad)*lines;
}
static inline uint32_t bio_bottom(uint32_t pixels,uint32_t pitch,uint32_t lines) {
    return pixels+(lines-1u)*pitch;
}
static inline uint32_t bio_bgr(uint32_t b,uint32_t g,uint32_t r,int format565) {
    /* The extra green bit only comes from 24-bit input. */
    uint32_t rg=format565 ? ((r&248u)<<8)|((g&252u)<<3)
                          : ((r&248u)<<7)|((g&248u)<<2);
    return rg|((b&248u)>>3);
}
static inline uint32_t bio_promote(uint32_t pixel) {
    return ((pixel&0x7fe0u)<<1)|(pixel&31u);
}
static inline uint32_t bio_blt_flags(uint32_t key,uint32_t selector) {
    if (!(key&1u)) return BIO_WAIT;
    return BIO_WAIT|((selector&1u) ? BIO_DEST_KEY : BIO_SOURCE_KEY);
}
#endif
