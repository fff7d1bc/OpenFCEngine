#ifndef FC_EFFECT_CATALOGUE_H
#define FC_EFFECT_CATALOGUE_H
#include <stdint.h>

uint32_t fc_effect_control(uint8_t id,uint32_t bank);
void fc_queue_nearby_effect(uint8_t id,uint32_t bank,uint32_t owner,uint32_t overrides);
int fc_register_effect(uint32_t definition,unsigned bytes,uint32_t bank);
int fc_register_aggregate(uint32_t definition);

#endif
