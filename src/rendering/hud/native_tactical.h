#ifndef FC_NATIVE_TACTICAL_H
#define FC_NATIVE_TACTICAL_H
#include <stdint.h>

uint32_t fc_radar_value(uint32_t position,uint32_t origin,uint32_t scale);
uint32_t fc_radar_cell(uint32_t value);
int fc_radar_intersects(uint32_t delta,uint32_t margin,uint32_t padded_extent);
uint32_t fc_radar_project(uint32_t delta);

uint32_t fc_radar_middle(uint32_t a,uint32_t b);
uint32_t fc_radar_depth(uint32_t heights);
uint32_t fc_radar_label(uint32_t sum,uint32_t *upper);

unsigned fc_radar_vertices(uint32_t x,uint32_t y,unsigned kind,uint16_t xy[8]);
#endif
