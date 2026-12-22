#ifndef FC_NATIVE_FRAGMENT_H
#define FC_NATIVE_FRAGMENT_H
#include "math/native_vector.h"

uint32_t fc_piece_fraction(uint32_t word,uint32_t span);
uint32_t fc_piece_acceleration(uint32_t product);
uint32_t fc_piece_rate(uint32_t component,uint32_t factor);
uint32_t fc_piece_velocity(uint32_t acceleration,uint32_t step);
#endif
