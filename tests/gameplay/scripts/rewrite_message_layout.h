/* Live, class-visible actor inbox. Delayed commands belong to the scheduler. */
#ifndef FC_REWRITE_MESSAGE_LAYOUT_H
#define FC_REWRITE_MESSAGE_LAYOUT_H
#include "gameplay/actors/rewrite_actor_layout.h"

enum { PC_MESSAGE_COMMAND=0, PC_MESSAGE_ARGUMENT=1, PC_MESSAGE_BYTES=2 };
static inline uint32_t pc_inbox_slot(uint32_t actor,unsigned i) {
    return actor+PC_ACTOR_INBOX+PC_MESSAGE_BYTES*i;
}
#endif
