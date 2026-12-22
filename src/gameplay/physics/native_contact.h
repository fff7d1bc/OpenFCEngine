#ifndef FC_NATIVE_CONTACT_H
#define FC_NATIVE_CONTACT_H
#include "math/native_vector.h"
#include "native_contact_bounds.h"
typedef struct {
    uint32_t center_x,center_y,center_z,radius_x,radius_z;
    uint32_t height,padding,area,volume;
} FcFootprint;

typedef struct {
    FcVector push;
    unsigned inside_x,inside_z;
} FcContact;

FcFootprint fc_footprint(uint32_t x,uint32_t z,uint32_t rx,uint32_t rz,uint32_t blend);
FcContact fc_contact_direction(FcVector delta,uint32_t flags,int within_height,
                               uint32_t radius_x,uint32_t radius_z);
#endif
