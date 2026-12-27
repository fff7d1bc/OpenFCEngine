#ifndef FC_ACTOR_FIRE_H
#define FC_ACTOR_FIRE_H

#include <stdint.h>

/* A probe still aims and can play the firing sound. Only a committed
   request spends ammunition or updates the rejection timer. */
uint8_t fc_fire_actor_weapon(uint32_t weapon,uint32_t actor,uint32_t parent,uint8_t commit);
#endif
