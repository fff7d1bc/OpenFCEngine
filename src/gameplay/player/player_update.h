#ifndef FC_PLAYER_UPDATE_H
#define FC_PLAYER_UPDATE_H
#include <stdint.h>

void fc_tick_player(uint32_t actor,uint32_t elapsed);
void fc_player_death(uint32_t actor);
#endif
