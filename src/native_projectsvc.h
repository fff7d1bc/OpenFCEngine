#ifndef FC_NATIVE_PROJECTSVC_H
#define FC_NATIVE_PROJECTSVC_H
#include "native_projection.h"

uint32_t fc_projection_pull(int16_t coordinate,int16_t strength);
uint32_t fc_projection_arc(int16_t center,int16_t from,int16_t to);
uint32_t fc_projection_shadow_key(int16_t center,int16_t from,int16_t to);
typedef struct { uint32_t x,y; } FcBeamOffset;
uint32_t fc_projection_radius(uint32_t radius,int16_t depth);
FcBeamOffset fc_projection_beam(uint32_t radius,uint32_t x,uint32_t y,uint32_t length);
#endif
