/* Endpoint observers link only into the isolated beam fixtures. */
#ifndef FC_STRAND_QUERIES_H
#define FC_STRAND_QUERIES_H
#include "rendering/effects/strand.h"
#include <stddef.h>

typedef struct {
    int16_t segments,rows;
    uint8_t red,green,blue;
    int16_t duration,amplitude,motion,interval;
    int8_t repeats;
    uint16_t damage,flags;
} FcStrandStyle;

_Static_assert(sizeof(FcStrandStyle)==22 && _Alignof(FcStrandStyle)==2 &&
               offsetof(FcStrandStyle,duration)==8 && offsetof(FcStrandStyle,damage)==18,
               "strand style ABI");

FcStrandStyle fc_strand_style(uint32_t definition);
uint32_t fc_fixed_endpoint(const volatile uint32_t point[3],uint16_t width,
                           uint16_t radius,uint16_t flags);
uint32_t fc_actor_endpoint(uint32_t actor,uint32_t model,uint8_t selector,
                           uint16_t width,uint16_t radius,uint16_t flags);
/* Takes ownership of both endpoints on success or failure. */
uint32_t fc_build_strand(uint32_t head,uint32_t tail,FcStrandStyle style);

void fc_emit_bolt(uint32_t span,int16_t width,uint32_t speed,uint32_t colour,
                  const volatile uint32_t start[3],const volatile uint32_t end[3]);
#endif
