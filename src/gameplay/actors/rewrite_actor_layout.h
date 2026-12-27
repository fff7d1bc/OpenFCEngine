/* Offsets in the PC records. They are byte displacements, never host
   pointers. Keep access width, sign extension and callback rereads at
   the call site. Only player actors have the player and proxy fields. */
#ifndef FC_REWRITE_ACTOR_LAYOUT_H
#define FC_REWRITE_ACTOR_LAYOUT_H
#include <stdint.h>

/* The radar and tactical map use a 32-entry actor palette. Mission
   setup clears entry zero and the scheduler pulses entries 17 to 19. */
enum { PC_ACTOR_PALETTE=0x50e380, PC_ACTOR_COLOUR_COUNT=32 };
static inline uint32_t pc_actor_colour_slot(unsigned index) {
    return PC_ACTOR_PALETTE+4*index;
}

enum {
    PC_ACTOR_SERIAL=0x4a2914,     /* last allocated identity */
    PC_ACTOR_HEAD=0x50e400, PC_ACTOR_TAIL=0x50e404,
    /* Roster selection sets the limit. Both player and actor weapons
       check the remaining slots before accepting a shot. */
    PC_ACTIVE_COUNT=0x50e420, PC_ACTIVE_LIMIT=0x50e424, PC_ACTIVE_SLOTS=0x50e428
};
enum {
    PC_ACTOR_NEXT=0,              /* next in the full roster */
    PC_ACTOR_METHOD=4,
    PC_ACTOR_ID=8,                 /* u32 with source tags */
    PC_ACTOR_INBOX=12,            /* four command/argument pairs */
    PC_ACTOR_NUMBER=20,            /* u16, mask depends on the lookup */
    PC_ACTOR_CLASS=22,             /* u8 */
    PC_ACTOR_GROUP=23,            /* u8 */
    PC_ACTOR_TEAM=24,              /* u8 */
    PC_ACTOR_DAMAGE_KIND=25,       /* u8, low nibble kept across contact */
    PC_ACTOR_CONTACT_DAMAGE=26,    /* i16 */
    PC_ACTOR_HEALTH=28,            /* i16 */
    PC_ACTOR_MAX_HEALTH=30,        /* i16 */
    PC_ACTOR_BANDS=32,             /* u8, enables band updates */
    PC_ACTOR_CHANNEL=33,          /* u8 */
    PC_ACTOR_CHANNEL_HANDLE=34,   /* i8 current spatial voice */
    PC_ACTOR_MARKER_STYLE=35,
    PC_ACTOR_FLAGS=36,             /* u32 */
    PC_ACTOR_MODEL=40,             /* start of the embedded model instance */
    PC_ACTOR_BASIS=44,             /* transform copied to the contact instance */
    PC_ACTOR_UP=PC_ACTOR_BASIS+12, PC_ACTOR_FORWARD=PC_ACTOR_BASIS+24,
    PC_ACTOR_X=80,                 /* i32, world coordinates */
    PC_ACTOR_Y=84,
    PC_ACTOR_Z=88,
    PC_ACTOR_BOUND_CENTER=92,      /* three i32 coordinates */
    PC_ACTOR_CENTER_Y=PC_ACTOR_BOUND_CENTER+4, PC_ACTOR_CENTER_Z=PC_ACTOR_BOUND_CENTER+8,
    PC_SQUAD_PART_COUNT=115,       /* i8 span of slots on class 28 */
    PC_ACTOR_REMAINS=116,          /* u32 reference for the death request */
    PC_ACTOR_KILLER=140,           /* u32 tagged identity */
    /* Model texture offsets. Capture changes each byte separately.
       The material reader adds the pair as a packed UV value. */
    PC_ACTOR_U_SHIFT=146, PC_ACTOR_V_SHIFT=147,
    /* Three u32 scripts copied from consecutive descriptor hook slots. */
    PC_ACTOR_HIT_SCRIPT=148,
    PC_ACTOR_RETIRE_SCRIPT=152,
    PC_ACTOR_EVENT_SCRIPT=156,     /* target changes, grants and selection */
    PC_ACTOR_DATA=172,             /* u32 class-specific record */
    PC_ACTOR_PLAYER=PC_ACTOR_DATA,
    PC_ACTOR_HEADING=176,          /* i16, 4096 units per turn */
    PC_PROXY_OWNER=180,            /* u32 player actor on a class 18 proxy */
    PC_ACTOR_SUPPORT=196,          /* u32 support actor */
    PC_ACTOR_PROXY=220,            /* u32 class 18 proxy on a player */
    PC_ACTOR_CAPTAIN_STATE=308,   /* u32 controller data, on Sky Captain */
    PC_ACTOR_PARTS=344,           /* one pointer on 20, four on 28 */
};

/* The attached map marker actor supplies eight indicators. Each has
   three mode bits, a style byte (shape above the five palette bits)
   and a pair of signed halfwords in Z, X order. */
enum {
    PC_MARKER_VIEW=160, PC_MARKER_PENDING=161, PC_MARKER_MODES=164,
    PC_MARKER_STYLES=168, PC_MARKER_POSITIONS=176,
    PC_MARKER_SLOTS=8, PC_MARKER_BYTES=PC_MARKER_POSITIONS+4*PC_MARKER_SLOTS
};
enum {
    PC_MARKER_COMPASS=1, PC_MARKER_MAP=2, PC_MARKER_RADAR=4, PC_MARKER_MODE_BITS=3
};
static inline uint32_t pc_marker_style(uint32_t marker,unsigned slot) {
    return marker+PC_MARKER_STYLES+slot;
}
static inline uint32_t pc_marker_position(uint32_t marker,unsigned slot) {
    return marker+PC_MARKER_POSITIONS+4*slot;
}

/* A mission guide replaces both player centers for actor selection
   and effects. It can also supply a camera preset. Command 115 replaces
   the third of the four bytes copied from its mission descriptor. */
enum {
    PC_ACTIVATION_CENTER=0x511c08,
    PC_CENTER_SETTINGS=284, PC_CENTER_PRESET=PC_CENTER_SETTINGS+2, /* i8 */
    PC_CENTER_HIDE_HUD=PC_CENTER_SETTINGS+3
};

/* Both insertion and removal update the link after the last retained
   actor. Before the first actor, that link is the head itself. */
static inline uint32_t pc_actor_link_after(uint32_t previous) {
    return previous ? previous+PC_ACTOR_NEXT : PC_ACTOR_HEAD;
}

enum {
    PC_PLAYER_METERS=84,           /* 20-byte record stride */
    PC_PLAYER_TARGET_ID=104,       /* u32 identity for a retained target */
    PC_PLAYER_TARGET=108,          /* u32 actor */
    PC_PLAYER_EXCLUDE=112,         /* u32 actor excluded from cycling */
    PC_PLAYER_IMPACT=162,          /* i16, stored damage feedback */
    PC_PLAYER_INDEX=193,           /* byte, signed for slot arithmetic */
    PC_PLAYER_SPAWN_X=196,         /* i32, world coordinates */
    PC_PLAYER_SPAWN_Y=200,
    PC_PLAYER_SPAWN_Z=204,
    PC_PLAYER_SHAKE=208,          /* i16, accumulated camera impulse */
    PC_PLAYER_SPAWN_HEADING=210,   /* i16, negative also selects form */
    PC_PLAYER_LOSS_MARKER=222,     /* u8, selects shorter PA delay */
    PC_PLAYER_RESPAWN=792,         /* i16, positive consumes this update */
    PC_PLAYER_EFFECT_TIME=794,     /* i16, countdown for impact kind 16 */
    PC_PLAYER_PROTECTION=806,      /* i16, positive prevents damage */
    PC_PLAYER_BYTES=808,
    PC_PLAYER_OVERRIDE=0x511f60    /* pair of byte gates for health and ammo */
};

enum {
    PC_METER_LIMIT=0, PC_METER_CURRENT=4, PC_METER_SCALE=8,
    PC_METER_THRESHOLD=12, PC_METER_BAND=16, PC_METER_ALARM=19, PC_METER_BYTES=20
};
static inline uint32_t pc_player_meter(uint32_t player,uint32_t index) {
    return player+PC_PLAYER_METERS+index*PC_METER_BYTES;
}
#endif
