#ifndef FC_STRAND_H
#define FC_STRAND_H
#include <stdint.h>

typedef struct {
    int16_t segments,rows;
    uint8_t red,green,blue;
    int16_t duration,amplitude,motion,interval;
    int8_t repeats;
    uint16_t damage,flags;
} FcStrandStyle;

FcStrandStyle fc_strand_style(uint32_t definition);
uint32_t fc_fixed_endpoint(const volatile uint32_t point[3],uint16_t width,
                           uint16_t radius,uint16_t flags);
uint32_t fc_actor_endpoint(uint32_t actor,uint32_t model,uint8_t selector,
                           uint16_t width,uint16_t radius,uint16_t flags);
/* Takes ownership of both endpoints on success or failure. */
uint32_t fc_build_strand(uint32_t head,uint32_t tail,FcStrandStyle style);
void fc_update_strands(uint32_t elapsed);
void fc_reset_strands(void);
void fc_drain_strands(void);
#endif
