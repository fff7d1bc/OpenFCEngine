/* Spawn registry descriptors and the PA per-category counters. */
#ifndef FC_REWRITE_ACTOR_ORDER_H
#define FC_REWRITE_ACTOR_ORDER_H
#include "gameplay/rewrite_session_layout.h"
#include "rewrite_actor_layout.h"

enum {
    PC_ORDER_TABLE=0x4a2fbc,
    PC_ORDER_DESCRIPTOR=4,      /* u32 on a registry entry */
    PC_ORDER_PERIOD=12, PC_ORDER_LIMIT=14, PC_ORDER_FLAGS=16,
    PC_ORDER_REMAINING=18,      /* i16, positive values are consumed */
    PC_ORDER_TIME=20,           /* i16, periodic request when negative */
    PC_ORDER_LIVE=22,           /* u16 wrapping count */
    PC_ORDER_CONDITION=24, PC_ORDER_ACTION=28,
    PC_ORDER_REQUEST=32,        /* embedded actor construction request */
    PC_ORDER_TEMPLATE=40,       /* u32, template number is the first word */
    PC_ORDER_TEAM=28, PC_ORDER_KIND=29, /* u8 on the template */
    PC_ORDER_CPU_COUNTERS=40,
    PC_ORDER_CREDIT_BYTES=4, PC_ORDER_RELEASED=0, PC_ORDER_CREATED=2
};

static inline uint32_t pc_order_player(unsigned i) {
    return PC_PLAYER_ACTORS+4*i;
}
static inline uint32_t pc_order_counter(uint32_t counters,unsigned category,unsigned field) {
    return counters+PC_ORDER_CREDIT_BYTES*category+field;
}
#endif
