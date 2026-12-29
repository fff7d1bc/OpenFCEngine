/* PC point and chain requests share two actor references. Each saved
   identity is the full actor ID, even though impact packets use only
   the source's 16-bit actor number. */
#ifndef FC_REWRITE_AREA_LAYOUT_H
#define FC_REWRITE_AREA_LAYOUT_H
#include "gameplay/physics/rewrite_contact_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "rendering/effects/rewrite_ribbon_layout.h"

/* Ending prevents reuse. Release returns a request to the free list. */
enum {
    FC_AREA_RELEASE=1, FC_AREA_ENDING=2, FC_POINT_STOP_AFTER_HIT=4,
    FC_AREA_RIBBON=0x57, FC_CHAIN_TARGET_LIMIT=10
};

enum {
    PC_AREA_LAST=0x4a2c90,
    PC_AREA_CHAINS=0x4a2c50, PC_AREA_POINTS=0x4a2ca8,
    /* A chain publishes its source during impact creation. Splash damage
       reads this actor key after the shake and flash callbacks. */
    PC_AREA_PENDING_SOURCE=0x4a2cb4, PC_AREA_LIST_FIRST=4,
    PC_AREA_NEXT=0, PC_AREA_RECIPIENT=4, PC_AREA_SOURCE=8, PC_AREA_PARENT=12,
    PC_AREA_RECIPIENT_ID=16, PC_AREA_SOURCE_ID=20,
    PC_AREA_REMAINING=24,         /* i32, 300 Hz */
    PC_AREA_AMOUNT=28,            /* i16, method 14 */
    PC_AREA_IMPACT_EFFECT=30,     /* u8 */
    PC_AREA_HANDLER=32, PC_AREA_CALLBACK=36,
    PC_AREA_ORIGIN=44,            /* three 16.16 coordinates */
    PC_AREA_ACTOR_RADIUS=PC_ACTOR_MODEL+PC_SHAPE_RADIUS
};

/* The same offset can be a signed flow component, flags or a count.
   The chain's remembered actors follow its origin. */
enum {
    PC_POINT_FLOW=40,             /* i16 */
    PC_POINT_FLAGS=42, PC_AREA_POINT_BYTES=56
};
enum {
    PC_CHAIN_FLAGS=40, PC_CHAIN_WALL_WAIT=41, /* i8, counted on impacts */
    PC_CHAIN_TARGET_COUNT=42, PC_CHAIN_IMPACT_KIND=43,
    PC_CHAIN_TARGETS=56, PC_AREA_CHAIN_BYTES=96
};
_Static_assert(PC_CHAIN_TARGETS+4*FC_CHAIN_TARGET_LIMIT==PC_AREA_CHAIN_BYTES,
               "remembered actor pointers fill the chain record");
static inline uint32_t pc_chain_target(uint32_t chain,unsigned slot) {
    return chain+PC_CHAIN_TARGETS+4*slot;
}
#endif
