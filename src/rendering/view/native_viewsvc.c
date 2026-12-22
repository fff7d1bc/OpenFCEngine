#include "native_viewsvc.h"
#include "math/native_vector.h"

/* Bits 1..4 mark visible quarters. Each also has four smaller
   bounds at positions 4*q+1 .. 4*q+4. Discard empty parents. */
uint32_t fc_view_quarter_result(uint32_t visible,unsigned quarter,uint32_t children) {
    unsigned bits=4*(quarter&7);
    visible|=children<<bits;
    return (visible&(30u<<bits))?visible:visible&~(1u<<(quarter&31));
}

/* Intersect the camera direction with the lower of the actor and ground
   planes. Form the half-slope reciprocal before the signed 16.16 product. */
FcViewRay fc_view_ray(uint32_t camera_y,uint32_t actor_y,uint32_t pitch) {
    uint32_t below=0u-actor_y;
    uint32_t dy=camera_y-actor_y-((below>>31)?below:0);
    uint32_t distance=fc_magnitude32(dy);
    uint32_t slope=fc_magnitude32(pitch);
    uint32_t divisor=fc_shift_signed(slope,1);
    /* The translated PC leaves the numerator in place for a zero divisor. */
    uint32_t reciprocal=divisor?0x80000000u/divisor:0x80000000u;
    return (FcViewRay){distance,reciprocal,((int32_t)pitch>0)!=((int32_t)dy>0)};
}

/* The four recursive masks describe quarters. Storage scans the four rows
   of a tile, with the first top-left child in the highest bit. */
uint32_t fc_view_tile_mask(uint32_t visible) {
    if (!(visible&1)) return 0;
    uint32_t bits=0;
    for (unsigned row=0;row<4;row++) {
        unsigned shift=5+8*(row>>1)+2*(row&1);
        uint32_t cells=visible>>shift;
        bits=bits<<4|(cells&1)<<3|(cells&2)<<1|(cells&16)>>3|(cells&32)>>5;
    }
    return bits;
}
