#ifndef FC_NATIVE_ATTACHMENT_H
#define FC_NATIVE_ATTACHMENT_H
#include <stdint.h>

uint32_t fc_attachment_pitch(uint32_t heading);
uint32_t fc_attachment_yaw(uint32_t heading,uint32_t base);
uint32_t fc_attachment_step(uint32_t current,uint32_t requested);
uint32_t fc_attachment_recoil(uint32_t remaining);
typedef struct { uint32_t coefficient,term,product; } FcArc;
FcArc fc_attachment_arc(uint32_t speed,uint32_t gravity,uint32_t distance,uint32_t height);
uint32_t fc_attachment_lead(uint32_t component,uint32_t rate);
#endif
