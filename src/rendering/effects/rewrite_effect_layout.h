/* Byte offsets in PC effect instances, definition tables and attachments.
   Timers are stored as signed 16-bit counters. The visible high byte of
   the policy word is sampled separately in the age pass. */
#ifndef FC_REWRITE_EFFECT_LAYOUT_H
#define FC_REWRITE_EFFECT_LAYOUT_H

#include "native_effect_bank.h"

/* Loose faces share a pool across the mission. The free list and the
   current population are distinct from each effect's list of live parts. */
enum {
    FRAGMENT_BASE=0x4a2900, FRAGMENT_FREE=0x4a2904, FRAGMENT_COUNT=0x50e8d8,
    FRAGMENT_BYTES=88, PART_NEXT=72
};

enum {
    PC_FX_DEFINITIONS=0x510c00, PC_FX_MODES=0x511400,
    PC_FX_AGGREGATES=0x4a0f70, PC_FX_ACTIVE=0x4a1370,
    PC_FX_ACTIVE_END=PC_FX_ACTIVE+4*FC_GENERATOR_HEADS,
    PC_FX_AGGREGATE_QUEUE=0x4a138c, PC_FX_AGGREGATE_POOL=0x4a13c8,
    PC_FX_NEWEST=0x4a13d4,
    PC_FX_INJURY_PUBLISH=0x4a13d8, /* u8, sampled by immediate effect requests */
    PC_FX_PROXIMITY=0x4a13dc, PC_FX_ATTACHMENTS=0x4a13e4
};
_Static_assert(PC_FX_DEFINITIONS+4*FC_EFFECT_SLOTS==PC_FX_MODES,
               "definition slots end at the mode table");
_Static_assert(PC_FX_ACTIVE_END==PC_FX_AGGREGATE_QUEUE,
               "the aggregate queue follows the active buckets");

static inline uint32_t pc_fx_bucket(uint32_t index) {
    return PC_FX_ACTIVE+4*index;
}

enum {
    PC_FX_NEXT=0, PC_FX_DELAY=4, PC_FX_SUCCESSOR=6, PC_FX_REPEATS=7, PC_FX_FINAL_TIMER=12,
    PC_FX_SELECTOR=14, PC_FX_FLAGS=15, PC_FX_MODE=16, PC_FX_CUE=17,
    PC_FX_WIDTH=18, PC_FX_REPEAT_TIMER=20, PC_FX_LIMIT=24, PC_FX_POLICY=26,
    PC_FX_POLICY_HIGH=PC_FX_POLICY+1, PC_FX_ATTACHMENT=28, PC_FX_DEFINITION=32,
    PC_FX_METHOD=36, PC_FX_POSE=52, PC_FX_AUXILIARY=108
};
enum {
    PC_FX_DEF_KIND=4, PC_FX_DEF_ID=20, PC_FX_DEF_SUCCESSOR=21,
    PC_FX_DEF_DELAY=36, PC_FX_DEF_REPEATS=40, PC_FX_DEF_PERIOD=42, PC_FX_DEF_RELAY=46,
    PC_FX_DEF_POLICY_HIGH=51
};
enum {
    PC_FX_LINK_OWNER=4, PC_FX_LINK_SOURCE=52, PC_FX_LINK_KIND=56,
    PC_FX_LINK_FLAGS=57, PC_FX_LINK_COUNT=58, PC_FX_LINK_RETAINED=62,
    PC_FX_LINK_U_SHIFT=64, PC_FX_LINK_V_SHIFT=65, PC_FX_LINK_GROUPS=66,
    PC_FX_LINK_REQUEST=68, PC_FX_LINK_HANDLER=72
};
/* Proximity requests carry a byte ID and byte flags. The owner ID is
   captured only for an actor and checked when evaluating proximity. */
enum {
    PC_FX_REQUEST_NEXT=0, PC_FX_REQUEST_ID=4, PC_FX_REQUEST_BANK=8,
    PC_FX_REQUEST_OWNER=16, PC_FX_REQUEST_OWNER_ID=20, PC_FX_REQUEST_OVERRIDES=24,
    PC_FX_REQUEST_FLAGS=28, PC_FX_REQUEST_BYTES=32
};
#endif
