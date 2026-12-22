/* Offsets in the PC actor and deferred-message records. Inbox and retry
   records share a two-byte prefix. The selector uses the full command
   before either byte is stored. */
#ifndef FC_REWRITE_MESSAGE_LAYOUT_H
#define FC_REWRITE_MESSAGE_LAYOUT_H
#include "gameplay/actors/rewrite_actor_layout.h"

enum {
    PC_MESSAGE_COMMAND=0, PC_MESSAGE_ARGUMENT=1, PC_MESSAGE_BYTES=2,
    PC_RETRY_TIMER=2,             /* i16 countdown */
    PC_RETRY_ACTOR=4,             /* u32 actor reference */
    PC_RETRY_ID=8,                /* u32 saved identity */
    PC_RETRY_BYTES=12,
    PC_RETRY_BASE=0x4a2918, PC_RETRY_MASK=0x4a2a98
};
static inline uint32_t pc_inbox_slot(uint32_t actor,unsigned i) {
    return actor+PC_ACTOR_INBOX+PC_MESSAGE_BYTES*i;
}
static inline uint32_t pc_retry_slot(unsigned i) {
    return PC_RETRY_BASE+PC_RETRY_BYTES*i;
}
#endif
