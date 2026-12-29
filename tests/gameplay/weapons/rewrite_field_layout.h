/* PC class 7 shells and class 15 mines share the same velocity slots.
   Their following words have different owners. All offsets are bytes. */
#ifndef FC_REWRITE_FIELD_LAYOUT_H
#define FC_REWRITE_FIELD_LAYOUT_H
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/combat/rewrite_impact_layout.h"

enum {
    PC_FIELD_CLEARANCE=PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS, /* i32, 16.16 */
    PC_FIELD_RADIUS=PC_ACTOR_MODEL+PC_SHAPE_RADIUS,            /* i16, 12 fractional bits */
    PC_FIELD_HIT_FLAGS=114,                                    /* u8 */
    PC_FIELD_VX=160, PC_FIELD_VY=164, PC_FIELD_VZ=168          /* i32, 16.16 per second */
};
/* PC_MOTION_DIRECTION and PC_MOTION_SPEED hold the normalized vector
   and its original length per tick. The velocity above stays unscaled. */
enum {
    PC_SPLIT_GRAVITY=172, PC_SPLIT_BLAST_RADIUS=176,                 /* i32, velocity change per second */
    PC_SPLIT_SUBTYPE=180, PC_SPLIT_EFFECT=181, /* u8 */
    PC_SPLIT_TARGET_ID=184, PC_SPLIT_TARGET=188,
    PC_SPLIT_SOURCE=PC_IMPACT_OWNER, PC_SPLIT_SOURCE_ID=196,
    PC_SPLIT_SOURCE_CENTER=200,           /* three i32 copied at setup */
    PC_SPLIT_BYTES=212
};
_Static_assert(PC_SPLIT_SOURCE_CENTER+12==PC_SPLIT_BYTES,"whole shell clone");

enum {
    PC_MINE_PREVIOUS=172,                 /* three 16.16 coordinates */
    PC_MINE_GRAVITY=184,                  /* i32, velocity change per second */
    PC_MINE_BLAST_RADIUS=188,             /* i32, passed to area damage */
    PC_MINE_MODE=192, PC_MINE_REMAINING=196,                /* i32, 300 Hz */
    PC_MINE_OWNER=PC_IMPACT_SOURCE, PC_MINE_OWNER_ID=PC_IMPACT_SOURCE_ID,
    PC_MINE_STATE=208, PC_MINE_ANGLE=209, /* u8 flags, u8 turns/256 */
    PC_MINE_RADIUS=210,                   /* i16, 12 fractional bits, zero disables scan */
    PC_MINE_BYTES=212
};
_Static_assert(PC_MINE_RADIUS+2==PC_MINE_BYTES,"mine scan radius ends the record");
#endif
