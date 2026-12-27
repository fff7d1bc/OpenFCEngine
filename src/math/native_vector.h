#ifndef FC_NATIVE_VECTOR_H
#define FC_NATIVE_VECTOR_H
#include <stdint.h>
#include "native_integer.h"
/* Bit patterns of signed two's-complement components. The rounding rules
   for distance, products and normalization are intentionally different. */
typedef struct { uint32_t x, y, z; } FcVector;
typedef struct { uint32_t major, correction, minor; } FcApproximation;
typedef struct { FcVector product; uint32_t sum; } FcDot;
typedef struct {
    FcVector scaled, squares;
    uint32_t sum;
} FcNormalization;
FcApproximation fc_distance3(FcVector point);
FcApproximation fc_distance2(uint32_t x, uint32_t y);
static inline uint32_t fc_distance_value(FcApproximation d) {
    return d.major+d.correction;
}
FcDot fc_dot(FcVector left, FcVector right);
uint32_t fc_largest_component(FcVector vector);
FcNormalization fc_normalize_prepare(FcVector vector, unsigned exponent);
FcVector fc_normalize_scale(FcVector vector, uint32_t factor);
unsigned fc_bit_index(uint32_t value);
unsigned fc_root_shift(uint32_t value, unsigned exponent);
uint32_t fc_unpack_root(uint16_t packed, unsigned shift);

/* The packed lookup consumes nonnegative squared lengths. A zero or
   negative scaled sum skips both the table read and the destination write. */
enum { FC_ROOT_COUNT=1024 };
uint32_t fc_inverse_root(uint32_t square, const volatile uint16_t *table);
int fc_normalize(FcVector *direction, const volatile uint16_t *table);

/* Drop 0..31 fractional bits with the same floor rounding as the
   signed shifts in the game. Most callers use a constant precision. */
static inline uint32_t fc_shift_signed(uint32_t value,unsigned bits) {
    return fc_asr32(value,bits);
}
#endif
