#ifndef FC_ACTOR_EFFECTS_H
#define FC_ACTOR_EFFECTS_H
#include <stdint.h>

void fc_queue_actor_effect(uint32_t actor);
void fc_drain_actor_effects(void);
void fc_start_actor_effect(uint32_t actor);
void fc_start_impact_effect(uint32_t actor);
void fc_set_actor_effect(uint32_t actor,uint8_t id,int start);
void fc_publish_injury_effects(uint32_t actor,uint16_t channels);
#endif
