/* Typed guest access and nested calls for simulation calls. */
#ifndef FC_REWRITE_SIMULATION_FRAME_H
#define FC_REWRITE_SIMULATION_FRAME_H
#include "rewrite_transfer.h"
#include "rewrite_child_call.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif
#include "rewrite_simulation.h"

static inline uint32_t sim_read(uint32_t p,unsigned width) {
    uint32_t v=fc_frame_load(p,width);
    return v;
}
static inline uint32_t sim_word(uint32_t p) { return sim_read(p,4); }
static inline uint32_t sim_i16(uint32_t p) { return fc_frame_signed16(sim_read(p,2)); }
static inline uint32_t sim_i8(uint32_t p) { return fc_frame_signed8(sim_read(p,1)); }
static inline void sim_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}

static inline void sim_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned argc) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,argc,observe);
}
#endif
