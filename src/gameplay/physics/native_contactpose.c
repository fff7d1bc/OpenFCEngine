#include "native_contactpose.h"

#include "math/native_integer.h"

/* Radius vectors have already been rotated. Bound the three
 * contributions before converting to the compact model units. */
FcContactInterval fc_contact_interval(uint32_t center,FcVector radii) {
    uint32_t span=fc_magnitude32(radii.x)+fc_magnitude32(radii.y)+fc_magnitude32(radii.z);
    return (FcContactInterval){fc_shift_signed(center-span,4),fc_shift_signed(center+span,4)};
}

uint32_t fc_flight_blend(uint32_t a,uint32_t b,uint32_t fraction) {
    return fc_shift_signed((b-a)*fraction,14);
}

uint32_t fc_contact_clamp(uint32_t distance,uint32_t reach) {
    int32_t gap=(int32_t)(distance-reach);
    return (uint32_t)(gap < -4096 ? -4096 : gap>4096 ? 4096 : gap);
}

/* Project the vector from the hit point to the footprint center.
   On a diagonal, wrap the sum or difference before signed division.
   A numerator from -3 through 3 truncates to zero and gives no push. */
FcWallProjection fc_wall_projection(unsigned surface,uint32_t dx,uint32_t dz) {
    switch (surface) {
    case 1: return (FcWallProjection){dx,0};
    case 2: return (FcWallProjection){0,dz};
    case 3: {
        uint32_t along=(uint32_t)((int32_t)(dx+dz)/4);
        return (FcWallProjection){along,along};
    }
    case 4: {
        uint32_t along=(uint32_t)((int32_t)(dx-dz)/4);
        return (FcWallProjection){along,0u-along};
    }
    default: return (FcWallProjection){dx,dz};
    }
}

uint32_t fc_surface_step(uint32_t delta) {
    return delta ? (delta>>31 ? 0u-0x24000u : 0x24000u) : 0;
}
