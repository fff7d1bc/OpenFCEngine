/* Actor fire-control records in the PC image. Offsets are bytes.
   Fetch live values at the call site, including after script calls. */
#ifndef FC_REWRITE_CADENCE_LAYOUT_H
#define FC_REWRITE_CADENCE_LAYOUT_H
#include "gameplay/scripts/rewrite_message_layout.h"

enum {
    PC_CADENCE_CONFIGS=0x4a2cb8, PC_CADENCE_CONFIG_COUNT=0x4a2fb8,
    PC_CADENCE_CAPACITY=0x50e424,   /* active actor slots, compared with PC_ACTIVE_COUNT */
    PC_CADENCE_SCRIPT=PC_ACTOR_EVENT_SCRIPT
};

/* fc_guest_load_actor_fire_config fills these 48-byte records. The two signed intervals have
   already been converted from authored units into simulation ticks. */
enum {
    PC_FIRE_KEY=0, PC_FIRE_ACTION=1,               /* u8 */
    PC_FIRE_CHARGES=2, PC_FIRE_BURST_SIZE=6,       /* i16 */
    PC_FIRE_REST_TICKS=8, PC_FIRE_SHOT_TICKS=10,   /* i16 */
    PC_FIRE_SOUND=28, PC_FIRE_SEGMENT_KIND=31,    /* u8, latter sent with method 14 */
    PC_FIRE_DESCRIPTORS=32,                        /* four 32-bit references */
    PC_FIRE_CONFIG_BYTES=48
};
static inline uint32_t pc_fire_config(uint32_t index) {
    return PC_CADENCE_CONFIGS+index*PC_FIRE_CONFIG_BYTES;
}

/* Authored per-actor settings. Negative keys disable the controller.
   Angles are whole arcs in a 4096-unit turn. */
enum {
    PC_AIM_KEY=0, PC_AIM_FLAGS=2,                    /* i16, u16 */
    PC_AIM_SCAN_MODE=4, PC_AIM_FIELD=5,              /* u8 */
    PC_AIM_VALUE=6, PC_AIM_ACQUIRE_ARC=8,             /* i16 */
    PC_AIM_RETAIN_ARC=10, PC_AIM_RANGE=12,           /* i16 */
    PC_AIM_PERIOD=14                                 /* i16 before conversion */
};

/* Live actor control. Dispatch consumes the pending byte and charge.
   The target pointer is paired with the full generation, distinct from
   the 14-bit actor number passed to a notification script. */
enum {
    PC_CADENCE_CONFIG=0,                             /* u32 reference */
    PC_CADENCE_FLAGS=4, PC_CADENCE_FLAGS_HIGH=5,      /* u16 and its high byte */
    PC_CADENCE_FIELD=6, PC_CADENCE_SCAN_MODE=7,       /* u8 */
    PC_CADENCE_VALUE=8, PC_CADENCE_RANGE=10,          /* i16, range before << 4 */
    PC_CADENCE_ACQUIRE=12, PC_CADENCE_RETAIN=16,      /* i32 facing cutoffs */
    PC_CADENCE_PERIOD=20, PC_CADENCE_COUNTDOWN=22,    /* i16 ticks */
    PC_CADENCE_TARGET=24, PC_CADENCE_TARGET_ID=28,    /* u32 */
    PC_CADENCE_CHARGES=32,                           /* i16, negative still fires */
    PC_CADENCE_PENDING=34, PC_CADENCE_SOCKET=35,      /* u8 pending, i8 socket */
    PC_CADENCE_TICKS=36, PC_CADENCE_SHOTS=38,         /* i16 */
    PC_CADENCE_BYTES=40
};
#endif
