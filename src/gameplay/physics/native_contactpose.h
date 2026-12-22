#ifndef FC_NATIVE_CONTACTPOSE_H
#define FC_NATIVE_CONTACTPOSE_H
#include "math/native_vector.h"

typedef struct { uint32_t lower,upper; } FcContactInterval;
FcContactInterval fc_contact_interval(uint32_t center,FcVector radii);
uint32_t fc_flight_blend(uint32_t a,uint32_t b,uint32_t fraction);
uint32_t fc_contact_clamp(uint32_t distance,uint32_t reach);

/* Each footprint ray returns a three-bit surface code. Zero is clear.
   The first hit of each nonzero code supplies the point for the push. */
static inline uint32_t fc_mark_surface(uint32_t seen,unsigned surface) {
    return surface && surface<=7 ? seen|(1u<<surface) : seen;
}
typedef struct { uint32_t x,z; } FcWallProjection;
FcWallProjection fc_wall_projection(unsigned surface,uint32_t dx,uint32_t dz);
uint32_t fc_surface_step(uint32_t delta);
#endif
