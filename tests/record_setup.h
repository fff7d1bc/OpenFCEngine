#ifndef FC_TEST_RECORD_SETUP_H
#define FC_TEST_RECORD_SETUP_H

#include "platform/game_memory.h"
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

#endif
