#ifndef FC_AMMUNITION_H
#define FC_AMMUNITION_H
#include <stdint.h>

uint32_t fc_weapon_definition(uint8_t id);
void fc_boost_slot(uint32_t actor,unsigned slot);
/* A negative amount fills the slot. Return whether it was full on entry. */
int fc_refill_slot(uint32_t actor,unsigned slot,int32_t amount);
#endif
