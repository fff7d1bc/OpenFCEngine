#ifndef FC_REWRITE_HEALTH_FRAME_H
#define FC_REWRITE_HEALTH_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "native_health.h"

/* A field can overlap the old argument slots. Keep the writes in order
   before the next actor read, but classify the captured values directly. */
static inline enum FcHealthBand pc_health_band(uint32_t frame,int32_t health,int32_t maximum) {
    MEM32(frame-4)=(uint32_t)maximum;
    MEM32(frame-8)=(uint32_t)health;
    MEM32(frame-12)=RECOMP_RETADDR;
    return fc_health_band(health,maximum).band;
}
#endif
