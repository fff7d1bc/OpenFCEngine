#ifndef FC_PLAYER_FIRE_H
#define FC_PLAYER_FIRE_H
#include <stdint.h>

void fc_fire_player_weapons(uint32_t actor);
void fc_trigger_weapon(uint32_t actor,unsigned slot);
void fc_fire_special(uint32_t actor,unsigned slot,uint8_t effect);
#endif
