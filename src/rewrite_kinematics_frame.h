/* Memory and call surface shared by the private motion and lighting
 * adapters. Switch destinations are code, observed as reads only by
 * the isolated original-image fixtures. */
#ifndef FC_REWRITE_KINEMATICS_FRAME_H
#define FC_REWRITE_KINEMATICS_FRAME_H
#include "rewrite_transfer.h"
#include "rewrite_child_call.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif
#include "rewrite_kinematics.h"

static inline uint32_t kin_read(uint32_t p,unsigned width) {
    uint32_t v=fc_frame_load(p,width);
    return v;
}
static inline void kin_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}

static inline void kin_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned argc) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,argc,observe);
}
#endif
