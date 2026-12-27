#ifndef FC_NATIVE_VIEW_H
#define FC_NATIVE_VIEW_H
#include <stdint.h>

typedef struct { uint32_t x,y,z,height; } FcViewOffset;
typedef struct { uint32_t radius,side,front,along_x,along_z; } FcViewOrbit;
void fc_shake_view(uint32_t actor,uint32_t impulse);
uint32_t fc_view_kick(uint32_t impulse);
uint32_t fc_view_gap(uint32_t position,uint32_t center,uint32_t margin);
FcViewOffset fc_view_offset(uint32_t anchor_y,uint32_t x,uint32_t y,uint32_t z,
                            uint32_t height,uint32_t damping,uint32_t correction);
FcViewOrbit fc_view_orbit(FcViewOffset offset,uint32_t pitch_sin,uint32_t pitch_cos,
                          uint32_t yaw_sin,uint32_t yaw_cos);
#endif
