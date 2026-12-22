/* V1 loading and random stream observations. Include after the tape
   streams, tick and optional media counters have been declared. */
#ifndef FC_TAPE_OBSERVATIONS_H
#define FC_TAPE_OBSERVATIONS_H
#include "resources/native_readersvc.h"
#include "math/native_rng.h"
#include "resources/rewrite_reader_layout.h"
#include "gameplay/rewrite_session_layout.h"

_Static_assert(RDR_CAPACITY==4,"v1 load batch capacity");
_Static_assert(FC_RING_WORDS==20,"v1 random stream width");

/* Comparison writes a second tape. Interactive playback drives the same
   simulation with a small live check and no output recording. */
static int tape_running(void){
    return writer.thread || (reader.file && reader.started && !reader.finished);
}
/* The loading parser executes resource programs before completed descriptors
 * register. Record the nonempty read batches, not the number of empty polls.
 * Playback leaves completed buffers in their original FIFO until a matching
 * batch is ready. Never inject an actor, a script result or a descriptor. */
static int tape_loading(void){
    return tape_running() && !tape_tick && MEM32(PC_PHASE)==FC_PHASE_LOADING;
}
unsigned fc_load_limit(void){
    if(!reader.file || !reader.batch_count || !tape_loading())return RDR_CAPACITY;
    unsigned head=MEM32(RDR_READY_HEAD);
    if(head>=RDR_CAPACITY)hle_fatal("invalid loading ring index");
    unsigned ready=0;
    while(ready<RDR_CAPACITY && MEM32(rdr_slot(RDR_READY,(head+ready)%RDR_CAPACITY)))ready++;
    if(!ready)return 0;
    if(reader.batch_index==reader.batch_count)hle_fatal("unexpected replay load batch");
    unsigned want=reader.batches[reader.batch_index];
    if(ready>=want){reader.batch_wait=0;return want;}
    if(!reader.batch_wait)reader.batch_wait=SDL_GetTicks();
    if((uint32_t)SDL_GetTicks()-reader.batch_wait>2000)hle_fatal("replay load batch stalled at %u",reader.batch_index);
    reader.held++;
    return 0;
}
void fc_load_taken(unsigned blocks){
    if(!blocks || !tape_loading())return;
    if(reader.file){
        if(!reader.batch_count)return; /* Legacy recordings lack this observation. */
        if(reader.batch_index>=reader.batch_count || blocks!=reader.batches[reader.batch_index++])
            hle_fatal("replay load batch mismatch");
    }
    tape_row('B',"blocks=%u",blocks);
}

static uint32_t tape_mix(uint32_t hash,uint32_t v){return (hash^v)*16777619u;}
static uint32_t tape_rng(uint32_t ring,uint32_t index){
    uint32_t h=MEM32(index);
    for(unsigned i=0;i<FC_RING_WORDS;i++)h=tape_mix(h,MEM32(ring+4*i));
    return h;
}
/* V1 checks each ring against the counter of the other stream.
   This historical pairing also applies to the viewer's drift check.
   Leave the simulation's own draw cursors with their respective rings. */
static void tape_v1_rng(uint32_t *first,uint32_t *second){
    *first=tape_rng(0x4a2b08,0x50e36c);
    *second=tape_rng(0x4a2ab8,0x50e370);
}
#endif
