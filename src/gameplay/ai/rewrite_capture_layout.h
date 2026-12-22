/* Two independent actor layouts. The class 36 point and the trigger
   pad share bound coordinates, but their private records differ. */
#ifndef FC_REWRITE_CAPTURE_LAYOUT_H
#define FC_REWRITE_CAPTURE_LAYOUT_H
#include "gameplay/actors/rewrite_actor_order.h"

enum {
    PC_CAPTURE_X=PC_ACTOR_BOUND_CENTER, PC_CAPTURE_Y=PC_CAPTURE_X+4,
    PC_CAPTURE_Z=PC_CAPTURE_Y+4, PC_CAPTURE_RADIUS=PC_CAPTURE_Z+4 /* i32 world units */
};

/* Class 36. Construction copies the six bytes at 246..251 from the
   mission descriptor. A and B here are two selectors on one actor. */
enum {
    PC_CAPTURE_SCRIPT=PC_ACTOR_EVENT_SCRIPT,
    PC_CAPTURE_SELECTOR_A=166, PC_CAPTURE_SELECTOR_B=222, /* u8 */
    PC_CAPTURE_OPPONENT_A=168, PC_CAPTURE_OPPONENT_B=220, /* u16 */
    PC_CAPTURE_TEAMS=246,             /* two u8 team IDs */
    PC_CAPTURE_BYTE35=248,            /* two u8 values for PC_ACTOR_BYTE_35 */
    PC_CAPTURE_ROUTE_STEPS=250,       /* two u8 increments */
    PC_CAPTURE_TRIGGER=252,           /* i16 before bias and << 4 */
    PC_CAPTURE_SIDE=254,              /* u8, zero when available */
    PC_CAPTURE_PAIR=260               /* u32 actor reference */
};

/* In the live session, both balances and totals use a signed player
   index. Reacquire the session and index independently for each. */
enum {
    PC_CAPTURE_TOTALS=124,           /* u32 on the session */
    PC_CPU_CAPTURE_COUNT=58,          /* u16 on the captain controller */
    PC_PLAYER_CAPTURE_COUNT=18,       /* u16 on the player record */
    PC_CAPTURE_PLAYER_BLOCK=64        /* u32 on the player, zero admits */
};
static inline uint32_t pc_capture_counter(uint32_t session,unsigned field,int8_t player) {
    return session+field+4u*(uint32_t)player;
}

/* Pad mode and timer are consumed by the trigger update. */
enum {
    PC_GRANT_CLIP=160, PC_GRANT_MODE=189,        /* clip record, u8 state */
    PC_GRANT_TRIGGER=198, PC_GRANT_TIMER=204,    /* i16 trigger, i16 countdown */
    PC_GRANT_ACTOR=208                            /* u32 recipient reference */
};
#endif
