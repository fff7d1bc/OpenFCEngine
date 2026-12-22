#ifndef FC_REWRITE_CONTACT_LAYOUT_H
#define FC_REWRITE_CONTACT_LAYOUT_H
#include "gameplay/actors/rewrite_actor_layout.h"
#include "native_contact_bounds.h"

enum {
    PC_CONTACT_RINGS=0x50e2e0,
    PC_CONTACT_ENTRY_BYTES=8, PC_CONTACT_FIRST=4,
    PC_CONTACT_RING_BYTES=PC_CONTACT_FIRST+FC_CONTACT_SLOTS*PC_CONTACT_ENTRY_BYTES,
    PC_CONTACT_RING_END=PC_CONTACT_RINGS+2*PC_CONTACT_RING_BYTES,
    PC_CONTACT_ID=0, PC_CONTACT_ACTOR=4,
    PC_PLAYER_COLLIDER=0x25c, PC_PLAYER_BOX=0x2dc,
    /* The next walk or hover step consumes this vector once. */
    PC_PLAYER_PUSH_X=0x150, PC_PLAYER_PUSH_Y=0x154, PC_PLAYER_PUSH_Z=0x158,
    PC_SHAPE_MODEL=0, PC_SHAPE_BASIS=4,
    PC_SHAPE_ORIGIN=40,             /* three words in the transform */
    PC_BASIS_ORIGIN=PC_SHAPE_ORIGIN-PC_SHAPE_BASIS,
    PC_SHAPE_X=52, PC_SHAPE_Y=56, PC_SHAPE_Z=60,
    PC_SHAPE_VOLUME_RADIUS=64, PC_SHAPE_HEIGHT=68, PC_SHAPE_RADIUS=70,
    PC_SHAPE_FRAME=72              /* signed halfword */
};

/* A model points to a table of boxes. Each part spans all its poses.
   Advancing to the next part keeps the same 16-byte pose offset. */
enum {
    PC_MODEL_CONTACT_FLAGS=12, PC_MODEL_CONTACT_BOXES=52,
    PC_MODEL_HAS_BOXES=0x08000000,
    PC_BOX_COUNT=0, PC_BOX_STRIDE=4, PC_BOX_FIRST=8,
    PC_BOX_POSE_SHIFT=4, PC_BOX_CENTER=0, PC_BOX_EXTENT=6,
    PC_BOX_VOLUME_RADIUS=12, PC_BOX_RADIUS=14
};
static inline uint32_t pc_contact_boxes(uint32_t table,uint32_t frame) {
    return table+PC_BOX_FIRST+(frame<<PC_BOX_POSE_SHIFT);
}

static inline uint32_t pc_contact_ring(uint32_t side) {
    return PC_CONTACT_RINGS+PC_CONTACT_RING_BYTES*side;
}
static inline uint32_t pc_contact_entry(uint32_t ring,unsigned slot) {
    return ring+PC_CONTACT_FIRST+PC_CONTACT_ENTRY_BYTES*slot;
}

/* Offsets from the player's support history. Positions are words, the
   previous heading is a signed halfword. No vertical translation here. */
enum {
    PC_PLAYER_SUPPORT_HISTORY=0xec,
    PC_HISTORY_PUSH_X=PC_PLAYER_PUSH_X-PC_PLAYER_SUPPORT_HISTORY,
    PC_HISTORY_PUSH_Z=PC_PLAYER_PUSH_Z-PC_PLAYER_SUPPORT_HISTORY,
    PC_LAST_SUPPORT_X=0x50, PC_LAST_SUPPORT_Z=0x54, PC_LAST_SUPPORT_YAW=0x58,
    PC_LAST_RIDER_X=0x5c, PC_LAST_RIDER_Z=0x60
};
#endif
