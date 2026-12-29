#ifndef FC_TEST_RECORD_SETUP_H
#define FC_TEST_RECORD_SETUP_H

#include "platform/game_memory.h"
#include "platform/records.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include <string.h>

/* These rule tests never draw a scene. Use the independent scratch
   region for their synthetic actors, terrain, and packets. No test
   records occupy slots in the shipping world layout. */
enum { FC_TEST_RECORD_BYTES=128*1024 };
#define TEST_RECORD(offset) (FC_DRAW_SCRATCH+(offset))

static inline void *fc_test_world_begin(void) {
    void *world=fc_game_storage_begin();
    if (world && !fc_game_draw_scratch(FC_TEST_RECORD_BYTES)) {
        fc_game_storage_end();
        return NULL;
    }
    return world;
}

static inline void fc_test_world_clear(void) {
    memset(fc_game_pointer(FC_WORLD_START),0,FC_WORLD_BYTES);
    memset(fc_game_pointer(TEST_RECORD(0)),0,FC_TEST_RECORD_BYTES);
}


/* Control the issued ID independently of publication order. */
uint32_t fc_test_actor_serial(void);
void fc_test_seed_actor_serial(uint32_t value);

/* Observe publication through the real links, independent of how the
   scheduler remembers its last actor. Limit malformed fixture cycles. */
static inline uint32_t fc_test_last_actor(void) {
    uint32_t actor=fc_get_u32(PC_ACTOR_HEAD),last=0;
    for (unsigned i=0;actor && i<65536;i++) {
        last=actor;
        actor=fc_get_u32(actor+PC_ACTOR_NEXT);
    }
    return actor?UINT32_MAX:last;
}
static inline void fc_test_link_actor(uint32_t actor) {
    uint32_t last=fc_test_last_actor();
    fc_set_u32(last?last+PC_ACTOR_NEXT:PC_ACTOR_HEAD,actor);
    fc_set_u32(actor+PC_ACTOR_NEXT,0);
}
#endif
