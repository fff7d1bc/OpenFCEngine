#ifndef FC_PLAYER_GROUND_H
#define FC_PLAYER_GROUND_H
#include <stdint.h>

uint32_t fc_player_contacts(uint32_t player);
void fc_player_stance(uint32_t actor,int using_item);
void fc_clamp_to_map(uint32_t position);
void fc_project_hover_velocity(const volatile uint32_t normal[3],volatile uint32_t velocity[3]);
void fc_carry_player(uint32_t rider,uint32_t platform);
#endif
