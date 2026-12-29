/* Fixed-width arithmetic shared by simulation and presentation.
   The unsigned representation keeps wraparound defined at INT32_MIN. */
#ifndef FC_NATIVE_INTEGER_H
#define FC_NATIVE_INTEGER_H
#include <stdint.h>

static inline uint32_t fc_magnitude32(uint32_t value) {
    return value>>31 ? 0u-value : value;
}

/* Signed 16.16 multiply. Keep bits 16 through 47 of the full product.
   A negative fraction rounds down. Truncate each product before adding. */
static inline uint32_t fc_fixed_product(uint32_t left,uint32_t right) {
    int64_t product=(int64_t)(int32_t)left*(int32_t)right;
    return (uint32_t)((uint64_t)product>>16);
}

/* Sign-preserving right shift for a known count in the range 0..31.
   This rounds a negative value down, unlike C integer division. */
static inline uint32_t fc_asr32(uint32_t value,unsigned count) {
    uint32_t sign=0u-(value>>31);
    return ((value^sign)>>count)^sign;
}
#endif
