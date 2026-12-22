#ifndef FC_NATIVE_RASTERDISPATCH_H
#define FC_NATIVE_RASTERDISPATCH_H

#include <stdint.h>
#include <string.h>

/* The original controls change the significand, not the x87 exponent
   range. A binary32 storage cast can underflow a finite intermediate.
   Retain the exponent of the host transport and trim the 29 extra bits
   of its significand. All nonzero finite intermediate values in the
   tested drawing domain are normal binary64 values. The physical stores
   to the edge lists still explicitly convert to float or int32. */
static inline double fc_rasterdispatch_precision(double value,uint16_t cw) {
    _Static_assert(sizeof(double)==sizeof(uint64_t),"binary64 host");
    if (cw&0x300u) return value;
    uint64_t bits;
    memcpy(&bits,&value,sizeof bits);
    const uint64_t exponent=UINT64_C(0x7ff0000000000000);
    if ((bits&exponent)==exponent || !(bits&exponent)) return value;
    const uint64_t step=UINT64_C(1)<<29;
    uint64_t residual=bits&(step-1);
    bits-=residual;
    switch ((cw>>10)&3) {
    case 0:
        if (residual>step/2 || (residual==step/2 && (bits&step))) bits+=step;
        break;
    case 1:
        if (residual && (bits>>63)) bits+=step;
        break;
    case 2:
        if (residual && !(bits>>63)) bits+=step;
        break;
    default: break;
    }
    memcpy(&value,&bits,sizeof value);
    return value;
}

static inline unsigned fc_rasterdispatch_top(uint32_t y0,uint32_t y1,uint32_t y2) {
    unsigned first=(int32_t)y1<(int32_t)y0;
    return (int32_t)y2<(int32_t)(first?y1:y0)?2u:first;
}

#endif
