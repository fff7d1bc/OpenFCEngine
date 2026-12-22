#include "native_initsvc.h"

/* A missing bit selects the sentinel just past this 32-bit mask. */
unsigned fc_first_set(uint32_t bits) {
    if (!bits) return 32;
    unsigned n=0;
    while (!(bits & 1u)) {
        bits>>=1;
        ++n;
    }
    return n;
}

/* The exceptional target path compares a signed, wrapped distance before
   scaling. Retain the middle 32 bits of the first signed product. */
FcRadiusResponse fc_radius_response(uint32_t radius,uint32_t distance,int16_t factor) {
    uint32_t divisor=(uint32_t)((int32_t)radius>>1);
    uint32_t scale=divisor?0x80000000u/divisor:0;
    uint64_t fraction=(uint64_t)((int64_t)(int32_t)scale*(int32_t)(radius-distance));
    return (FcRadiusResponse){scale,(uint32_t)(fraction>>32)<<16,
                              (uint32_t)(fraction>>16)*(uint32_t)(int32_t)factor};
}
