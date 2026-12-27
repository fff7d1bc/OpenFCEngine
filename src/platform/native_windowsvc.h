#ifndef FC_NATIVE_WINDOWSVC_H
#define FC_NATIVE_WINDOWSVC_H
#include <stdint.h>

/* The PC profile initializer consumes four consecutive 15-bit draws. */
static inline uint32_t wv_profile_random(uint32_t *seed) {
    *seed=*seed*UINT32_C(214013)+UINT32_C(2531011);
    return (*seed>>16)&0x7fffu;
}

/* The original takes a 32-bit absolute value before signed division.
   NEG of 0x80000000 keeps the bit pattern and a negative remainder. */
static inline uint32_t wv_profile_draw(uint32_t draw) {
    uint32_t magnitude=(int32_t)draw<0?0u-draw:draw;
    return (uint32_t)((int32_t)magnitude%1000);
}
#endif
