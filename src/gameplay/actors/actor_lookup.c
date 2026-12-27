#include "actor_lifecycle.h"
#include "rewrite_actor_layout.h"
#include "platform/records.h"

/* A tagged request matches the complete live identity. The caller
   decides which source bits, if any, to strip. */
uint32_t fc_find_actor_by_id(uint32_t identity) {
    uint32_t actor=fc_get_u32(PC_ACTOR_HEAD);
    while (actor && fc_get_u32(actor+PC_ACTOR_ID)!=identity)
        actor=fc_get_u32(actor+PC_ACTOR_NEXT);
    return actor;
}

/* Authored numbers are unsigned 16-bit values. A sign-extended carrier
   request of -1 cannot match an actor numbered 65535. */
uint32_t fc_find_actor_by_number(uint32_t number) {
    uint32_t actor=fc_get_u32(PC_ACTOR_HEAD);
    while (actor && fc_get_u16(actor+PC_ACTOR_NUMBER)!=number)
        actor=fc_get_u32(actor+PC_ACTOR_NEXT);
    return actor;
}
