/* Actor effect selectors and ordinary projectile fields, in bytes.
   Live reads remain in the boundary, including through callbacks. */
#ifndef FC_REWRITE_IMPACT_LAYOUT_H
#define FC_REWRITE_IMPACT_LAYOUT_H
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"

/* The actor's selector byte can name an effect or an aggregate.
   The class map chooses only one link to inspect for the effect bank.
   On class 2, +192 is a saved target identity, never an owner pointer. */
enum {
    PC_IMPACT_BRANCHES=0x42bfac, PC_IMPACT_CATEGORIES=PC_IMPACT_BRANCHES+6*4,
    PC_IMPACT_CLASSES=18, PC_IMPACT_SELECTOR=PC_ACTOR_BANDS, /* u8 */
    PC_IMPACT_OWNER=192,            /* class 7 only */
    PC_IMPACT_SOURCE=200, PC_IMPACT_SOURCE_ID=204, /* classes 2 and 15 */
    PC_IMPACT_POLICY=24, PC_IMPACT_ALTERNATE=26 /* u8 in aggregate */
};
static inline uint32_t pc_impact_aggregate(uint32_t index) {
    return PC_FX_AGGREGATES+4*(uint8_t)index;
}
/* Each group starts with the impact ID, then three health-band IDs. */
static inline uint32_t pc_impact_channel(uint32_t channel) {
    return 4+4*(uint8_t)channel;
}

/* Class 2 motion. Spawn and range are quantized by 8 bits. The heading
   of this projectile and the lead estimate of its target both use the
   actor's direction vector and scalar at +120 and +132. */
enum {
    PC_FLIGHT_BRANCHES=0x423a7c,
    PC_FLIGHT_FORWARD=PC_ACTOR_BASIS+24,       /* third column */
    PC_FLIGHT_FRAME=112,                      /* i16 */
    PC_FLIGHT_CHILD_EFFECT=115,               /* u8 */
    PC_FLIGHT_DIRECTION=PC_MOTION_DIRECTION,
    PC_FLIGHT_SPEED=PC_MOTION_SPEED,
    PC_FLIGHT_SPAWN_X=160, PC_FLIGHT_SPAWN_Y=162, PC_FLIGHT_SPAWN_Z=164,
    PC_FLIGHT_RANGE=166,                      /* i16 */
    PC_FLIGHT_PREVIOUS=168,                   /* three i32 */
    PC_FLIGHT_BANK=180,                       /* three i32, distinct from proxy owner */
    PC_FLIGHT_TARGET_ID=192, PC_FLIGHT_TARGET=196,
    PC_FLIGHT_SOURCE=PC_IMPACT_SOURCE, PC_FLIGHT_SOURCE_ID=PC_IMPACT_SOURCE_ID,
    PC_FLIGHT_BLAST=208, PC_FLIGHT_ACCELERATION=210, PC_FLIGHT_NOMINAL=212,
    PC_FLIGHT_SPIN=214, PC_FLIGHT_OPERAND=216, PC_FLIGHT_TIMER=218,
    PC_FLIGHT_SUBTYPE=220, PC_FLIGHT_SELECTOR=221, /* two bytes */
    PC_FLIGHT_MODE=224, PC_FLIGHT_OPTIONS=228,
    PC_FLIGHT_ANIM=232, PC_FLIGHT_CLIP=PC_FLIGHT_ANIM+PC_ANIM_CLIP,
    PC_FLIGHT_ANIM_FRAME=PC_FLIGHT_ANIM+PC_ANIM_FRAME, PC_FLIGHT_BYTES=252
};
enum {
    PC_FLIGHT_PLAYER_TIMER=804,              /* i16 on the player record */
    PC_FLIGHT_MODEL_ANIM=16, PC_FLIGHT_MODEL_BOUNDS=52, /* model pointers */
    PC_FLIGHT_BOUND_STRIDE=16, PC_FLIGHT_BOUND_POINT=8
};
#endif
