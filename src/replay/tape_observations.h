/* V1 loading and random stream observations. Include after the tape
   streams, tick and optional media counters have been declared. */
#ifndef FC_TAPE_OBSERVATIONS_H
#define FC_TAPE_OBSERVATIONS_H
#include "platform/records.h"
#include "resources/native_readersvc.h"
#include "math/native_rng.h"
#include "resources/archive_reader.h"
#include "gameplay/rewrite_session_layout.h"

_Static_assert(RDR_CAPACITY==4,"v1 load batch capacity");
_Static_assert(FC_RING_WORDS==20,"v1 random stream width");

/* Comparison writes a second tape. Interactive playback drives the same
   simulation with a small live check and no output recording. */
static int tape_running(void){
    return writer.thread || (reader.file && reader.started && !reader.finished);
}
/* Only S records supply random input. Keep early seeds in order until the
   mission opens its recording, even when the first two seeds differ. */
static uint32_t tape_seed(uint32_t live){
    if(!tape_pending && !tape_running())return live;
    unsigned seed=live;
    if(reader.file && sscanf(tape_next('S'),"seed=%u",&seed)!=1)
        fc_player_fatal("missing replay seed");
    if(writer.thread)tape_row('S',"seed=%u",seed);
    else if(tape_pending && tape_seed_count<sizeof tape_seeds/sizeof *tape_seeds)
        tape_seeds[tape_seed_count++]=seed;
    return seed;
}
/* The loading parser executes resource programs before completed descriptors
 * register. Record the nonempty read batches, not the number of empty polls.
 * Playback leaves completed buffers in their original FIFO until a matching
 * batch is ready. Never inject an actor, a script result or a descriptor. */
static int tape_loading(void){
    return tape_running() && !tape_tick && fc_get_u32(PC_PHASE)==FC_PHASE_LOADING;
}
unsigned fc_load_limit(void){
    if(!reader.file || !reader.batch_count || !tape_loading())return RDR_CAPACITY;
    unsigned ready=fc_reader_ready_count();
    if(ready>RDR_CAPACITY)fc_player_fatal("invalid loading ring index");
    if(!ready)return 0;
    if(reader.batch_index==reader.batch_count)fc_player_fatal("unexpected replay load batch");
    unsigned want=reader.batches[reader.batch_index];
    if(ready>=want){reader.batch_wait=0;return want;}
    if(!reader.batch_wait)reader.batch_wait=SDL_GetTicks();
    if((uint32_t)SDL_GetTicks()-reader.batch_wait>2000)fc_player_fatal("replay load batch stalled at %u",reader.batch_index);
    reader.held++;
    return 0;
}
void fc_load_taken(unsigned blocks){
    if(!blocks || !tape_loading())return;
    if(reader.file){
        if(!reader.batch_count)return; /* Legacy recordings lack this observation. */
        if(reader.batch_index>=reader.batch_count || blocks!=reader.batches[reader.batch_index++])
            fc_player_fatal("replay load batch mismatch");
    }
    tape_row('B',"blocks=%u",blocks);
}

static uint32_t tape_mix(uint32_t hash,uint32_t v){return (hash^v)*16777619u;}
static uint32_t tape_rng(const FcRandomStream *ring,uint32_t cursor){
    for(unsigned i=0;i<FC_RING_WORDS;i++)cursor=tape_mix(cursor,ring->word[i]);
    return cursor;
}
/* V1 checks each ring against the counter of the other stream.
   This historical pairing also applies to the viewer's drift check.
   Leave the simulation's own draw cursors with their respective rings. */
static void tape_v1_rng(const FcRandomState *state,uint32_t *first,uint32_t *second){
    *first=tape_rng(&state->stream[0],state->stream[1].cursor);
    *second=tape_rng(&state->stream[1],state->stream[0].cursor);
}
#endif
