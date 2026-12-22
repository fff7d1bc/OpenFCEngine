/* Health bar size comes from a published display record. Its colour
   uses live health, which can differ for a tick at a death or respawn. */
#ifndef FC_NATIVE_METER_H
#define FC_NATIVE_METER_H
#include "math/native_integer.h"

typedef struct { uint32_t ratio,red,green,blue; } FcMeterColour;
typedef struct { uint32_t rounded; int32_t extent; unsigned carry; } FcMeterFill;

/* Signed 16.16 ratio. The channel products wrap separately. The opponent
   bar can use negative health even when the local bar has clamped it. */
static inline FcMeterColour fc_meter_colour(int32_t health,int32_t maximum,int local) {
    uint32_t current=local && health<0?0:(uint32_t)health;
    int32_t numerator=(int32_t)(current<<16);
    uint32_t ratio=maximum?(uint32_t)((int64_t)numerator/maximum):0;
    return (FcMeterColour){ratio,127u+fc_asr32(0u-63u*ratio,16),
                           31u+fc_asr32(96u*ratio,16),fc_asr32(64u*ratio,16)};
}

static inline FcMeterFill fc_meter_fill(uint32_t product,int local) {
    uint32_t adjusted=product+32768;
    uint32_t pixels=fc_asr32(adjusted,16);
    int32_t extent=(int8_t)pixels;
    return (FcMeterFill){pixels,local && extent<0?0:extent,(adjusted>>15)&1};
}

/* The opponent uses a strict live comparison even on a split screen.
   The local display takes its warning from the most recent refresh. */
static inline int fc_opposing_warning(uint32_t current,uint32_t maximum) {
    return (int32_t)(3*current)<(int32_t)maximum;
}
#endif
