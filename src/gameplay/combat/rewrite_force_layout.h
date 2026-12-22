/* Class 31. Offsets in the construction request, its two referenced
   records and the live actor. Vectors contain three 32-bit components. */
#ifndef FC_REWRITE_FORCE_LAYOUT_H
#define FC_REWRITE_FORCE_LAYOUT_H
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"

enum {
    PC_FORCE_BUNDLE=4, PC_FORCE_DEFINITION=8, PC_FORCE_BUNDLE_GRAPH=24,
    PC_FORCE_DEF_ROUTE=36, PC_FORCE_DEF_HEIGHT=PC_FORCE_DEF_ROUTE+PC_ROUTE_CFG_HEIGHT,
    PC_FORCE_DEF_RADIUS=56, PC_FORCE_DEF_GAIN=58,       /* i16 */
    PC_FORCE_DEF_PERIODS=60,                           /* two i16, on then off */
    PC_FORCE_DEF_CURVE=64, PC_FORCE_DEF_SHAPE=65, PC_FORCE_DEF_FLAGS=66 /* u8 */
};
enum {
    PC_FORCE_ROUTE=160,
    PC_FORCE_HISTORY=284, PC_FORCE_VECTOR_BYTES=12, PC_FORCE_VECTORS=2,
    PC_FORCE_RADIUS=308, PC_FORCE_GAIN=310,           /* i16 */
    PC_FORCE_ON_TIME=312, PC_FORCE_OFF_TIME=314,      /* i16 */
    PC_FORCE_CURVE=316, PC_FORCE_SHAPE=317,           /* u8 */
    PC_FORCE_TIMER=318,                               /* i16 remaining in this interval */
    PC_FORCE_FLAGS=320, PC_FORCE_CHANNEL=321,         /* u8 */
    PC_FORCE_SCALE=324,                               /* i32, 0x10000000 / radius */
    PC_FORCE_BYTES=328
};

/* Command 110 sets the enable bit independently of the on/off clock.
   The player pass requires both the enable bit and the on interval. */
enum {
    PC_FORCE_ENABLE_COMMAND=110,
    PC_FORCE_ENABLED=1, PC_FORCE_INCLUDE_Y=2, PC_FORCE_REQUIRE_HOVER_BLEND=4,
    PC_FORCE_ALTERNATE=64, PC_FORCE_ON=128,
    PC_FORCE_ACTIVE_MASK=PC_FORCE_ENABLED|PC_FORCE_ON
};
enum { PC_FORCE_RADIAL=1, PC_FORCE_ALONG_Z=2, PC_FORCE_ALONG_X=3 };

static inline uint32_t pc_force_history(uint32_t actor,uint32_t player_index) {
    return actor+PC_FORCE_HISTORY+PC_FORCE_VECTOR_BYTES*player_index;
}
#endif
