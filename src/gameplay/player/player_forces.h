#ifndef FC_PLAYER_FORCES_H
#define FC_PLAYER_FORCES_H
#include <stdint.h>

/* Both forms start with a vertical acceleration selected by the caller.
   Walking includes gravity here. Hover adds lift and gravity afterwards. */
void fc_walk_force(uint32_t actor,uint32_t speed,uint32_t strafe,uint32_t diagonal,
                   volatile uint32_t force[3]);
void fc_hover_force(uint32_t actor,uint32_t speed,uint32_t strafe,uint32_t diagonal,
                    volatile uint32_t force[3]);
/* A shove suppresses idle braking for this step, even without movement input. */
int fc_apply_player_push(uint32_t actor,volatile uint32_t force[3]);
#endif
