#ifndef FC_NATIVE_MATH_H
#define FC_NATIVE_MATH_H
#include <stdint.h>

/* Floor of 256 times the square root of an unsigned word. */
uint32_t fc_root_q16(uint32_t value);
/* Largest multiplier whose product fits in an unsigned word. */
uint32_t fc_reciprocal(uint32_t divisor);

/* Packed reciprocal square roots for vector normalization. */
enum { FC_ROOT_COUNT=1024 };
void fc_build_norm_table(uint16_t table[FC_ROOT_COUNT]);
#endif
