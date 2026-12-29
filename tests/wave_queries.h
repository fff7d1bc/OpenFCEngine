/* Damage observers for nested wave and area hit fixtures. */
#ifndef FC_WAVE_QUERIES_H
#define FC_WAVE_QUERIES_H
#include "gameplay/combat/damage.h"
void fc_ring_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,
                    uint32_t inner,uint32_t source,uint8_t planes);
void fc_cone_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,
                    uint32_t inner,const volatile uint32_t direction[3],uint32_t threshold,
                    uint32_t source);
#endif
