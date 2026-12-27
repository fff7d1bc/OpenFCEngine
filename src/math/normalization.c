/* Direction normalization uses a quantized reciprocal square root. The
   table belongs to the caller, shared by simulation and rendering. */
#include "native_vector.h"

uint32_t fc_inverse_root(uint32_t square, const volatile uint16_t *table) {
    unsigned exponent=square ? fc_bit_index(square) : 0;
    unsigned shift=fc_root_shift(square,exponent);
    return fc_unpack_root(table[square>>shift],shift);
}

int fc_normalize(FcVector *direction, const volatile uint16_t *table) {
    unsigned exponent=fc_bit_index(fc_largest_component(*direction));
    FcNormalization n=fc_normalize_prepare(*direction,exponent);
    /* A zero or wrapped negative sum leaves the original vector untouched. */
    if (!n.sum || n.sum>>31) return 0;
    uint32_t factor=fc_inverse_root(n.sum,table);
    *direction=fc_normalize_scale(n.scaled,factor);
    return 1;
}
