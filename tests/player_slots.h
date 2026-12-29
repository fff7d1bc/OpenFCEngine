#ifndef FC_TEST_PLAYER_SLOTS_H
#define FC_TEST_PLAYER_SLOTS_H
#include <stdint.h>

/* Publish a key for a scene without constructing its player block. A live
   pilot must be created and released through the regular lifecycle. */
uint32_t fc_test_player_key(uint32_t side);
void fc_test_set_player(uint32_t side,uint32_t actor);
#endif
