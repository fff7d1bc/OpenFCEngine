#ifndef FC_PLAYER_MOTION_H
#define FC_PLAYER_MOTION_H
#include <stdint.h>

/* Elapsed time drives steering. Steps count the fixed movement intervals
   contained in this update. Both forms return the total landing damage. */
uint32_t fc_hover_player(uint32_t actor,uint32_t elapsed,uint32_t steps,uint32_t actions);
uint32_t fc_walk_player(uint32_t actor,uint32_t steps,uint32_t actions);
#endif
