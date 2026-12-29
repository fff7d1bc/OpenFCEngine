#ifndef FC_TEST_COMPONENT_QUERIES_H
#define FC_TEST_COMPONENT_QUERIES_H
#include "gameplay/actors/actor_callbacks.h"
#include "rendering/models/animation.h"
#include <stdlib.h>

/* These two encounters start with live, unanimated components. */
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) { (void)bytes; (void)kind; abort(); }
void fc_queue_actor_effect(uint32_t actor) { (void)actor; abort(); }
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message; abort();
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    (void)header; (void)state; (void)forward; (void)index; abort();
}
uint32_t fc_clip_step(uint32_t actor,uint32_t track,uint32_t elapsed,uint32_t selector) {
    (void)actor; (void)track; (void)elapsed; (void)selector; abort();
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    (void)instance; (void)frame; abort();
}
#endif
