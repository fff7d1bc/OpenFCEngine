#ifndef FC_PLAYER_FORM_H
#define FC_PLAYER_FORM_H
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t landing_damage;
    bool started_change;
} FcPlayerMotion;

/* Drive a single player update. The caller emits the transformation
   effect before applying any landing damage, even on the same step. */
FcPlayerMotion fc_move_player(uint32_t actor,uint32_t elapsed,uint32_t steps);
#endif
