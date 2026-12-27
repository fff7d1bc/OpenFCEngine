/* Integer square root and reciprocal. See native_math_rules_test.c for
   the rounding bounds and the special result for division by zero. */
#include "native_math.h"

uint32_t fc_root_q16(uint32_t value) {
    if (!value) return 0;
    uint64_t area = (uint64_t)value << 16;
    /* Start above the root at a power of two. Integer Newton iteration
       decreases until the floor. A final step may go back up by one. */
    unsigned bits = 0;
    for (uint32_t n = value; n; n >>= 1) ++bits;
    uint32_t side = 1u << (8 + (bits + 1) / 2);
    for (;;) {
        uint32_t next = (side + (uint32_t)(area / side)) / 2;
        if (next >= side) return side;
        side = next;
    }
}

uint32_t fc_reciprocal(uint32_t divisor) {
    return divisor ? UINT32_MAX / divisor : UINT32_MAX;
}

void fc_build_norm_table(uint16_t table[FC_ROOT_COUNT]) {
    for (unsigned i = 0; i < FC_ROOT_COUNT; ++i) {
        /* Keep the leading 11 bits. The low five bits of the packed
           word count how many places to shift the mantissa back. */
        uint32_t mantissa = fc_root_q16(fc_reciprocal(i));
        unsigned shift = 0;
        while (mantissa > 0x7ff) {
            mantissa >>= 1;
            ++shift;
        }
        table[i] = (uint16_t)((mantissa << 5) | shift);
    }
}
