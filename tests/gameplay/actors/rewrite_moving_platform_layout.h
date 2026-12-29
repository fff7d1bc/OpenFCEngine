/* PC class 25. Offsets in bytes. Shared actor fields retain their
   original widths. The last six words have two distinct meanings. */
#ifndef FC_REWRITE_MOVING_PLATFORM_LAYOUT_H
#define FC_REWRITE_MOVING_PLATFORM_LAYOUT_H
#include "rewrite_actor_layout.h"

enum {
    PC_PLATFORM_DEF=8,              /* pointer in the init descriptor */
    PC_PLATFORM_DEF_MODE=36, PC_PLATFORM_DEF_FLAGS=37, /* u8 */
    PC_PLATFORM_DEF_LAYER=38,       /* i8 terrain query selector */
    PC_PLATFORM_DEF_STOP=39,        /* u8 spatial effect */
    PC_PLATFORM_DEF_HEIGHT=40,      /* i16, times 16 in world coordinates */
    PC_PLATFORM_DEF_HEADING=42,     /* i16, 4096 units per turn */
    PC_PLATFORM_DEF_TRAVEL=44,      /* i32 displacement or 16.16 angle */
    PC_PLATFORM_DEF_RATE=48         /* i32 before division by 300 */
};
enum {
    PC_PLATFORM_SECOND=PC_ACTOR_BASIS+12, /* orientation columns, three i32 each */
    PC_PLATFORM_THIRD=PC_ACTOR_BASIS+24,
    PC_PLATFORM_DISTANCE_LIMIT=110,        /* i16, times 16 in world coordinates */
    PC_PLATFORM_FRAME=112,         /* i16 bounds index */
    PC_PLATFORM_LAST_AXIS=120,     /* three i32, copied on movement */
    PC_PLATFORM_MODE=160, PC_PLATFORM_DIRECTION=161, PC_PLATFORM_FLAGS=162,
    PC_PLATFORM_LOOP=163, PC_PLATFORM_STOP=164, /* all five u8 */
    PC_PLATFORM_SPEED=168,         /* i32 per elapsed unit */
    PC_PLATFORM_FROM_X=172, PC_PLATFORM_FROM_Y=176, PC_PLATFORM_FROM_Z=180,
    PC_PLATFORM_TO_X=184, PC_PLATFORM_TO_Y=188, PC_PLATFORM_TO_Z=192, /* i32 */
    PC_PLATFORM_FROM_ANGLE=172, PC_PLATFORM_ANGLE=176,
    PC_PLATFORM_HEADING=180, PC_PLATFORM_TO_ANGLE=184, /* 32-bit angle words */
    PC_PLATFORM_BYTES=196
};
enum {
    PC_PLATFORM_MODEL_BOUNDS=52,   /* model pointer to bounds data */
    PC_PLATFORM_BOUNDS_DATA=8,
    FC_PLATFORM_SUPPORTS=24,
    PC_PLATFORM_SUPPORT_COUNT=0x4a3020, PC_PLATFORM_SUPPORT_LIST=0x4a39c8,
    PC_PLATFORM_SUPPORT_BYTES=8, PC_PLATFORM_SUPPORT_MATERIAL=4 /* u8 after pointer, moved as a word */
};
#endif
