#ifndef FC_MODEL_ANIMATION_H
#define FC_MODEL_ANIMATION_H
#include <stdint.h>

void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index);
uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags);
/* Bit zero signals an endpoint. Following groups of six bits hold events
   in encounter order, including events after a clip change. */
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector);
void fc_frame_bounds(uint32_t instance,uint32_t frame);
#endif
