#ifndef FC_PLAYER_SURFACE_H
#define FC_PLAYER_SURFACE_H
#include <stdint.h>

void fc_turn_from_contact(uint32_t actor);
uint32_t fc_landing_damage(uint32_t actor,uint32_t speed);
void fc_step_on_surface(uint32_t actor,uint32_t material);
#endif
