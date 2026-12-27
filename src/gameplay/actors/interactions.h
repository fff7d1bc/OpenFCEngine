#ifndef FC_ACTOR_INTERACTIONS_H
#define FC_ACTOR_INTERACTIONS_H
#include "actor_callbacks.h"

/* PC selector zero asks for the upper surface and one for the lower.
   Remaining selectors are indices, including signed out-of-range values. */
static inline int32_t fc_surface_rank(int32_t layer) {
    return layer==0?-1:layer==1?-2:layer-2;
}
int fc_can_use(uint8_t filter,uint16_t target,uint32_t other,uint32_t request);
uint8_t fc_actor_effect_code(uint32_t actor);
void fc_initialize_marker(FcActorMessage message);
void fc_tick_video_surface(uint32_t actor);
#endif
