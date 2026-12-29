#ifndef FC_TARGETING_H
#define FC_TARGETING_H
#include <stdint.h>

/* UINT32_MAX means outside the radius or aiming cone. */
uint32_t fc_target_distance(uint32_t source,uint32_t target,uint32_t radius,uint32_t cutoff);
uint32_t fc_nearest_target(uint32_t source,uint32_t exclude,uint32_t radius,uint32_t cutoff);
void fc_acquire_target(uint32_t actor,uint8_t automatic);
void fc_tick_target(uint32_t actor,uint32_t delta);
#endif
