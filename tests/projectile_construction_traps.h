/* A capture fixture must stop at the request, before descriptor setup. */
#ifndef FC_TEST_PROJECTILE_CONSTRUCTION_TRAPS_H
#define FC_TEST_PROJECTILE_CONSTRUCTION_TRAPS_H
#include "gameplay/actors/actor_factory.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/models/animation.h"
#include <stdlib.h>

void fc_queue_actor_effect(uint32_t actor) {
    (void)actor; abort();
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    (void)header; (void)state; (void)forward; (void)index; abort();
}
#endif
