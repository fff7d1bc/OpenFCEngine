/* Typed guest access and nested calls for surface and segment queries. */
#ifndef FC_REWRITE_TERRAIN_FRAME_H
#define FC_REWRITE_TERRAIN_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif
#include "rewrite_terrain.h"

static inline uint32_t terrain_read(uint32_t p,unsigned width) {
    uint32_t v=fc_frame_load(p,width);
    return v;
}
static inline void terrain_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}

static inline void terrain_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned argc) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,argc,observe);
}
#endif
