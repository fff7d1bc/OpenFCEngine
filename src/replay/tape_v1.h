/* The v1 recording format describes the running game. No reads in this
   file advance a stream, service an actor or depend on the display. */
#ifndef FC_TAPE_V1_H
#define FC_TAPE_V1_H
#include <stdio.h>
#include "platform/records.h"
#include "math/native_rng.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/actor_catalog.h"
#include "gameplay/actors/rewrite_actor_layout.h"

_Static_assert(FC_RING_WORDS==20,"v1 random stream width");

static inline uint32_t tape_mix(uint32_t hash,uint32_t v){return (hash^v)*16777619u;}
static inline uint32_t tape_rng(const FcRandomStream *ring,uint32_t cursor){
    for(unsigned i=0;i<FC_RING_WORDS;i++)cursor=tape_mix(cursor,ring->word[i]);
    return cursor;
}
/* V1 checks each ring against the counter of the other stream.
   This historical pairing also applies to the viewer's drift check.
   Leave the simulation's own draw cursors with their respective rings. */
static inline void tape_v1_rng(const FcRandomState *state,uint32_t *first,uint32_t *second){
    *first=tape_rng(&state->stream[0],state->stream[1].cursor);
    *second=tape_rng(&state->stream[1],state->stream[0].cursor);
}

/* The breakup initializer leaves the max-health halfword in recycled
 * storage. Keep the low half read by the scheduler. Legacy recordings
 * compare both halves, including any previous contents. */
static inline uint32_t tape_actor_health(int debris,unsigned kind,uint32_t method,uint32_t word){
    return debris && kind==FC_CLASS_BREAKUP && method==FC_ACTOR_BREAKUP ? word&0xffffu : word;
}

/* Position labels in existing recordings put Z first. The actor digest
   below uses memory order (X, Y, Z). The viewer checks these labels too. */
static inline void tape_v1_position(char *out,size_t bytes,unsigned tick,uint32_t player,uint32_t session) {
    uint32_t owners=session+PC_SESSION_OUTPOSTS;
    snprintf(out,bytes,"tick=%u phase=%u x=%d y=%d z=%d hp=%d funds=%d enemy=%d ground=%d air=%d owners=%u,%u,%u,%u",
        tick,fc_get_u32(PC_PHASE),
        player?(int32_t)fc_get_u32(player+PC_ACTOR_Z):0,
        player?(int32_t)fc_get_u32(player+PC_ACTOR_Y):0,
        player?(int32_t)fc_get_u32(player+PC_ACTOR_X):0,
        player?(int16_t)fc_get_u16(player+PC_ACTOR_HEALTH):0,
        (int32_t)fc_get_u32(session+PC_SESSION_POINTS),(int32_t)fc_get_u32(session+PC_SESSION_CPU_POINTS),
        (int32_t)fc_get_u32(session+PC_SESSION_GROUND),(int32_t)fc_get_u32(session+PC_SESSION_AIR),
        fc_get_u32(owners),fc_get_u32(owners+4),fc_get_u32(owners+8),fc_get_u32(owners+12));
}

/* The four command/argument pairs end at the first zero command. Padding
   and unused arguments can contain bytes from the previous occupant.
   The health word normally includes both current and maximum health. */
static inline uint32_t tape_v1_actor(uint32_t hash,uint32_t actor,int debris) {
    for(unsigned j=0;j<4;j++){
        uint32_t q=actor+PC_ACTOR_INBOX+2*j;
        if(!fc_get_u8(q))break;
        hash=tape_mix(hash,fc_get_u16(q));
    }
    unsigned kind=fc_get_u8(actor+PC_ACTOR_CLASS);
    hash=tape_mix(hash,fc_get_u16(actor+PC_ACTOR_NUMBER)&32767);
    hash=tape_mix(hash,kind);
    hash=tape_mix(hash,fc_get_u8(actor+PC_ACTOR_TEAM));
    hash=tape_mix(hash,fc_get_u32(actor+PC_ACTOR_ID));
    hash=tape_mix(hash,tape_actor_health(debris,kind,fc_get_u32(actor+PC_ACTOR_METHOD),
                                      fc_get_u32(actor+PC_ACTOR_HEALTH)));
    hash=tape_mix(hash,fc_get_u32(actor+PC_ACTOR_X));
    hash=tape_mix(hash,fc_get_u32(actor+PC_ACTOR_Y));
    return tape_mix(hash,fc_get_u32(actor+PC_ACTOR_Z));
}
#endif
