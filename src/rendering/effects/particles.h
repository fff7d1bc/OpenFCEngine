#ifndef FC_PARTICLES_H
#define FC_PARTICLES_H
#include <stdint.h>

uint32_t fc_create_cloud(uint32_t definition);
void fc_tick_clouds(uint32_t head,uint32_t elapsed);
uint32_t fc_create_glow(uint32_t definition);
void fc_tick_glows(uint32_t head,uint32_t elapsed);

void fc_begin_cloud_tint(uint32_t owner);
void fc_tint_particle(uint32_t owner,uint32_t cell,const uint32_t steps[3]);
#endif
