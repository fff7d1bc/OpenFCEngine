/* Live player state shared across input, mission commands and the view.
   Pass a player record, not its actor. A callback can change the record,
   so readers sample the live bytes at the point of use. */
#ifndef FC_PLAYER_STATE_H
#define FC_PLAYER_STATE_H
#include "rewrite_form_layout.h"
#include "platform/records.h"

/* Each button owns two words, its mask and its last edge state. The map
   latch lives at the opposite end of the record from the other buttons. */
typedef enum {
    PC_PLAYER_TARGET_LATCH=52, PC_PLAYER_USE_LATCH=60,
    PC_PLAYER_CAMERA_LATCH=68, PC_PLAYER_SPECIAL_LATCH=76,
    PC_PLAYER_MAP_LATCH=PC_PLAYER_MAP_STATE-4
} FcPlayerLatch;

static inline uint32_t fc_player_actions(uint32_t player) {
    return fc_get_u32(player+PC_PLAYER_ACTIONS);
}
static inline void fc_player_set_actions(uint32_t player,uint32_t actions) {
    fc_set_u32(player+PC_PLAYER_ACTIONS,actions);
}
static inline void fc_player_bind_latch(uint32_t player,FcPlayerLatch latch,uint32_t mask) {
    fc_set_u32(player+latch,mask);
    fc_set_u32(player+latch+4,2); /* released */
}
static inline uint32_t fc_player_latch_state(uint32_t player,FcPlayerLatch latch) {
    return fc_get_u32(player+latch+4);
}
/* Only a fresh press produces zero. A held button reports three. */
static inline int fc_player_pressed(uint32_t player,FcPlayerLatch latch) {
    return fc_player_latch_state(player,latch)==0;
}

enum {
    PC_PLAYER_TRACKING=768,        /* radar and tactical marker table */
    PC_PLAYER_MAP_CENTER=772,      /* three world coordinates */
    PC_PLAYER_MAP_GATE=786,        /* u8, 255 allows a toggle */
    PC_PLAYER_MAP_SPEED_Z=788, PC_PLAYER_MAP_SPEED_X=790 /* signed halfwords */
};

/* Opening the map also suppresses ordinary movement and weapon input. */
static inline uint8_t fc_player_map_open(uint32_t player) {
    return fc_get_u8(player+PC_PLAYER_SUPPRESS_INPUT);
}
static inline void fc_player_set_map_open(uint32_t player,uint8_t open) {
    fc_set_u8(player+PC_PLAYER_SUPPRESS_INPUT,open);
}

enum {
    PC_PLAYER_GRANT_LATCH=160,     /* i16, supply pad controls the view */
    PC_PLAYER_CAMERA_MODE=164,     /* u8, the next byte belongs to weapons */
    PC_PLAYER_CAMERA_ACTIVE=166, PC_PLAYER_CAMERA_ALTERNATE=167, /* i8 choice indices */
    PC_PLAYER_CAMERA_RISE=168, PC_PLAYER_CAMERA_RETRY=170, /* signed clocks */
    PC_PLAYER_CAMERA_ID=172,       /* i8, the next byte is the player form */
    PC_PLAYER_CAMERA_HOLD=174,     /* i16, may finish below zero */
    PC_PLAYER_CAMERA_CHASE=176,    /* three offset words */
    PC_PLAYER_CAMERA_HEIGHT=212, PC_PLAYER_CAMERA_SPEED=216,
    PC_PLAYER_MUZZLE=764,          /* i8, negative hides the flash */
    PC_PLAYER_CAMERA_OVERRIDE=785  /* i8, temporary preset or failed search */
};

static inline uint32_t fc_player_camera_id(uint32_t player) {
    return (uint32_t)(int8_t)fc_get_u8(player+PC_PLAYER_CAMERA_ID);
}

enum { FC_CAMERA_HOLD_TICKS=900 };

/* The preferred view is entry one. Byte zero is a tag. */
static inline void fc_player_reset_camera_search(uint32_t player) {
    fc_set_u8(player+PC_PLAYER_CAMERA_ALTERNATE,1);
    fc_set_u8(player+PC_PLAYER_CAMERA_ACTIVE,1);
    fc_set_u16(player+PC_PLAYER_CAMERA_RETRY,0);
}

/* Both a manual selection and an accepted script request restart the
   hold. Falling back outside a camera region changes only the mode. */
static inline void fc_player_change_camera(uint32_t player,uint8_t mode) {
    fc_set_u8(player+PC_PLAYER_CAMERA_MODE,mode);
    fc_player_reset_camera_search(player);
    fc_set_u16(player+PC_PLAYER_CAMERA_HOLD,FC_CAMERA_HOLD_TICKS);
}

/* First life and Assault respawns clear temporary effects after the
   new shape is live. Keep the chosen camera, its search and held keys. */
static inline void fc_player_clear_transients(uint32_t player) {
    fc_set_u8(player+PC_PLAYER_LOSS_MARKER,0);
    fc_set_u8(player+PC_PLAYER_SURFACE_FACTOR,0);
    fc_set_u8(player+PC_PLAYER_FORM_BLOCKED,0);
    fc_set_u16(player+PC_PLAYER_BLINK,0);
    fc_set_u16(player+PC_PLAYER_PROTECTION,0);
    fc_set_u16(player+PC_PLAYER_SHAKE,0);
    fc_set_u16(player+PC_PLAYER_IMPACT,0);
}

#endif
