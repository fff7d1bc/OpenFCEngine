/* Unrelated host callbacks are traps in the isolated handler checks. */
#ifndef FC_TEST_PROJECTILE_TRAPS_H
#define FC_TEST_PROJECTILE_TRAPS_H
#include "projectile_construction_traps.h"
#include "wreckage_queries.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "rendering/effects/actor_effects.h"
#include "audio/game_audio.h"
#include "resources/game_pool.h"
#include <assert.h>

static inline void check_projectile_center(uint32_t actor,uint32_t packed) {
    for (unsigned i=0;i<3;i++) {
        uint32_t total=0;
        for (unsigned j=0;j<3;j++)
            total+=fc_get_u32(actor+44+12*j+4*i)*(uint32_t)(int16_t)fc_get_u16(packed+2*j);
        int32_t value=(int32_t)total;
        int32_t delta=value/4096-(value%4096<0);
        assert(fc_get_u32(actor+92+4*i)==fc_get_u32(actor+80+4*i)+(uint32_t)delta);
    }
}

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message; abort();
}
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    (void)program; (void)event; (void)initial; (void)owner; abort();
}
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) { (void)bytes; (void)kind; abort(); }
void fc_stop_actor_sound(int index) { (void)index; abort(); }
#endif
