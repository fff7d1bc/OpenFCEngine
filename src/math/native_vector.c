/* Integer geometry, based on the Windows fixed math observations. Narrow
   after each product, even for negative values. Signed comparisons use the
   order obtained by flipping the sign bit. No signed overflow or signed
   right shift is required. */
#include "native_vector.h"
#include "native_integer.h"

static int less(uint32_t a, uint32_t b) {
    return (a ^ 0x80000000u) < (b ^ 0x80000000u);
}

FcApproximation fc_distance3(FcVector point) {
    uint32_t x = fc_magnitude32(point.x), y = fc_magnitude32(point.y), z = fc_magnitude32(point.z);
    uint32_t large = less(x,y) ? y : x, small = less(x,y) ? x : y;
    uint32_t major = less(large,z) ? z : large;
    uint32_t middle = less(large,z) ? large : z;
    return (FcApproximation){major, fc_shift_signed(middle + small, 2), small};
}

FcApproximation fc_distance2(uint32_t x, uint32_t y) {
    x = fc_magnitude32(x);
    y = fc_magnitude32(y);
    uint32_t large = less(x,y) ? y : x, small = less(x,y) ? x : y;
    uint32_t major = large, delta = small;
    if (less(fc_shift_signed(large,1),small)) {
        delta = large - small;
        major = fc_shift_signed(75u * large + 106u * small,7);
    }
    uint32_t minor = fc_shift_signed(delta,6);
    return (FcApproximation){major, fc_shift_signed(delta,2) - minor, minor};
}

FcDot fc_dot(FcVector a, FcVector b) {
    FcVector p = {fc_fixed_product(a.x,b.x), fc_fixed_product(a.y,b.y), fc_fixed_product(a.z,b.z)};
    return (FcDot){p, p.x + p.y + p.z};
}

/* This stage compares the sign of a wrapping difference. In particular
   INT32_MIN does not behave as an ordinary positive magnitude. */
static uint32_t max_difference(uint32_t a, uint32_t b) {
    return (b-a) >> 31 ? a : b;
}
uint32_t fc_largest_component(FcVector v) {
    return max_difference(max_difference(fc_magnitude32(v.x),fc_magnitude32(v.y)),fc_magnitude32(v.z));
}
static uint32_t rescale(uint32_t v, unsigned exponent) {
    return exponent > 20 ? fc_shift_signed(v,(exponent-20)&31) : v << ((20-exponent)&31);
}
FcNormalization fc_normalize_prepare(FcVector v, unsigned exponent) {
    FcVector scaled = {rescale(v.x,exponent),rescale(v.y,exponent),rescale(v.z,exponent)};
    FcDot d = fc_dot(scaled,scaled);
    return (FcNormalization){scaled,d.product,d.sum};
}
FcVector fc_normalize_scale(FcVector v, uint32_t factor) {
    return (FcVector){fc_fixed_product(v.x,factor),fc_fixed_product(v.y,factor),
                      fc_fixed_product(v.z,factor)};
}

unsigned fc_bit_index(uint32_t word) {
    unsigned bit = 0;
    while ((word >>= 1)) ++bit;
    return bit;
}
unsigned fc_root_shift(uint32_t value, unsigned exponent) {
    unsigned leading = value ? 31 - exponent : 32;
    return leading < 22 ? 22 - (leading & ~1u) : 0;
}
uint32_t fc_unpack_root(uint16_t packed, unsigned shift) {
    uint32_t mantissa = packed >> 5;
    return fc_shift_signed(mantissa << (packed & 31), shift/2);
}
