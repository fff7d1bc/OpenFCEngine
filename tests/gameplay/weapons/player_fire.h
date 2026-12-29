#ifndef FC_PLAYER_FIRE_H
#define FC_PLAYER_FIRE_H
#include <stdint.h>

void fc_fire_player_weapons(uint32_t actor);
/* Standalone host fixtures can exercise one trigger. */
void fc_trigger_weapon(uint32_t actor,unsigned slot);
#endif
