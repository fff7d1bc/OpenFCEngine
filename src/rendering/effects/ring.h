#ifndef FC_RING_H
#define FC_RING_H

#include <stdint.h>

uint32_t fc_create_ring(uint32_t definition);
void fc_update_rings(uint32_t first,uint32_t elapsed);
void fc_draw_area_pulses(void);
void fc_draw_rings(uint32_t first,const void *eye);
#endif
