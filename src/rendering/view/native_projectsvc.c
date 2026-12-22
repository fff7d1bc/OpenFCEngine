#include "native_projectsvc.h"
#include "math/native_vector.h"

/* The radial variant adds acceleration proportional to each local
   coordinate. Round and narrow each axis before the velocity update. */
uint32_t fc_projection_pull(int16_t coordinate,int16_t strength) {
    return (uint32_t)(int16_t)fc_shift_signed((uint32_t)(coordinate*strength),12);
}

/* Subdivide each side of the projected diamond and bow the midpoint
   toward a circle. The flat renderer sorts each triangle separately. */
uint32_t fc_projection_arc(int16_t center,int16_t from,int16_t to) {
    return center+fc_shift_signed((uint32_t)(3*(from+to-2*center)),2);
}
uint32_t fc_projection_shadow_key(int16_t center,int16_t from,int16_t to) {
    return fc_shift_signed((uint32_t)(5*(center+from+to)+center),4)-512;
}

/* Two truncating signed divisions set the projected width. The final
   fixed-point shift rounds negative components toward minus infinity. */
uint32_t fc_projection_radius(uint32_t radius,int16_t depth) {
    return depth?(uint32_t)((int64_t)(int32_t)(radius<<12)/depth):radius<<12;
}
FcBeamOffset fc_projection_beam(uint32_t radius,uint32_t x,uint32_t y,uint32_t length) {
    uint32_t scale=(int32_t)length>0?(uint32_t)((int32_t)(radius<<10)/(int32_t)length):0;
    return (FcBeamOffset){fc_shift_signed(scale*x,10),fc_shift_signed(scale*y,10)};
}
