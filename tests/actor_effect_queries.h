/* Real actor effect entry points for the linked generator fixtures. */
#ifndef FC_ACTOR_EFFECT_QUERIES_H
#define FC_ACTOR_EFFECT_QUERIES_H
#include <stdint.h>
void fc_queue_actor_effect(uint32_t actor);
void fc_set_actor_effect(uint32_t actor,uint8_t id,int start);
void fc_publish_injury_effects(uint32_t actor,uint16_t channels);
#endif
