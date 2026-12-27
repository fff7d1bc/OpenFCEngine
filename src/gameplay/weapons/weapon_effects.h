#ifndef FC_WEAPON_EFFECTS_H
#define FC_WEAPON_EFFECTS_H
#include <stdint.h>

uint32_t fc_matches_player_impact(uint32_t source);
void fc_shot_flash(uint32_t actor,uint32_t amount);
void fc_shot_point(uint32_t source,uint32_t parent,uint32_t target,uint32_t model,uint8_t socket,uint32_t amount);
void fc_shot_chain(uint32_t actor,uint32_t target,uint32_t model,uint8_t socket,uint32_t amount);
int fc_area_effect(uint32_t actor,uint32_t amount,uint32_t variant);
#endif
