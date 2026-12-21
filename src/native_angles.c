/* Two direction encodings coexist in the PC simulation. Short
 * bearings divide the slope directly. Fine bearings use a quantized
 * reciprocal and interpolate in the original irregular knot table. */
#include "native_angles.h"
#include "native_integer.h"
#include "native_vector.h"

FcSinCos fc_orient_wave(uint32_t s,uint32_t c,unsigned quadrant) {
    switch (quadrant) {
    case 0:return (FcSinCos){s,c};
    case 1:return (FcSinCos){c,0u-s};
    case 2:return (FcSinCos){0u-s,0u-c};
    default:return (FcSinCos){0u-c,s};
    }
}

uint32_t fc_angle_magnitude(uint32_t value) {
    return fc_magnitude32(value);
}

int fc_steeper(uint32_t x,uint32_t y) {
    /* The original compares the magnitudes as signed words even when
     * the input was INT_MIN. */
    return (int32_t)x < (int32_t)y;
}

FcShortRatio fc_short_ratio(uint32_t minor,uint32_t major) {
    /* Shift as a word before widening. The host translation returns
     * zeros on a zero divisor. Retail callers normally avoid it. */
    int64_t n=(int32_t)(minor<<5), d=(int32_t)major;
    if (!d) return (FcShortRatio){0,0};
    return (FcShortRatio){(uint32_t)(n/d),(uint32_t)(n%d)};
}

FcBearingRatio fc_bearing_ratio(uint32_t x,uint32_t y) {
    uint32_t a=fc_angle_magnitude(x),b=fc_angle_magnitude(y);
    int swap=fc_steeper(a,b);
    uint32_t n=swap?a:b, d=swap?b:a;
    uint32_t half=fc_shift_signed(fc_angle_magnitude(d),1);
    unsigned sector=((x>>31)<<1)|((y>>31)<<2)|(unsigned)swap;
    return (FcBearingRatio){fc_angle_magnitude(n),half?0x80000000u/half:0,
                           sector,((int32_t)n<=0)!=((int32_t)d<=0)};
}

uint32_t fc_bearing_high(uint32_t a,uint32_t b) {
    int64_t product=(int64_t)(int32_t)a*(int32_t)b;
    return (uint32_t)((uint64_t)product>>32)<<16;
}

uint32_t fc_bearing_sector(unsigned sector,uint32_t offset) {
    /* One full turn spans 2^24, but do not wrap the signed result. */
    const uint32_t quarter=1u<<22;
    static const int8_t origin[]={0,1,2,1,0,-1,-2,-1};
    uint32_t base=(uint32_t)origin[sector]*quarter;
    return ((0x96u>>sector)&1) ? base-offset : base+offset;
}
