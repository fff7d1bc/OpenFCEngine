#include "native_view.h"
#include "math/native_integer.h"
#include "math/native_vector.h"

uint32_t fc_view_kick(uint32_t impulse) {
    int32_t kick=(int32_t)impulse/4;
    return kick>255?255u:(uint32_t)kick;
}

uint32_t fc_view_gap(uint32_t position,uint32_t center,uint32_t margin) {
    return fc_magnitude32(position-(center<<8))-margin;
}

static uint32_t damped(uint32_t velocity,uint32_t weight) {
    return (uint32_t)((int32_t)(velocity*weight)/256);
}

FcViewOffset fc_view_offset(uint32_t anchor_y,uint32_t x,uint32_t y,uint32_t z,
                            uint32_t height,uint32_t damping,uint32_t correction) {
    uint32_t weight=256u-(uint32_t)((int32_t)damping/2);
    uint32_t rise=fc_shift_signed((21u*correction)<<8,16);
    return (FcViewOffset){damped(x,weight),anchor_y+damped(y,weight)-rise,damped(z,weight),
                          height+(uint32_t)((int32_t)anchor_y/2)};
}

/* The camera first tilts away from its anchor, then orbits that
 * offset. Preserve the integer rounding at each product. */
FcViewOrbit fc_view_orbit(FcViewOffset offset,uint32_t pitch_sin,uint32_t pitch_cos,
                          uint32_t yaw_sin,uint32_t yaw_cos) {
    uint32_t divisor=fc_magnitude32(pitch_cos)>>1;
    uint32_t ratio=fc_fixed_product(divisor?0x80000000u/divisor:0,fc_magnitude32(pitch_sin));
    if (((int32_t)pitch_sin>0)!=((int32_t)pitch_cos>0)) ratio=0u-ratio;
    uint32_t distance=fc_magnitude32(fc_fixed_product(ratio,offset.height-offset.y));
    return (FcViewOrbit){distance,fc_fixed_product(offset.z,yaw_sin),
                         fc_fixed_product(offset.x,yaw_cos),fc_fixed_product(offset.x,yaw_sin),
                         fc_fixed_product(offset.z,yaw_cos)};
}
