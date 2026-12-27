#ifndef FC_LEVEL_TERRAIN_H
#define FC_LEVEL_TERRAIN_H
#include <stdint.h>

enum { FC_LEVEL_SECTION_COUNT=104 };

void fc_begin_level_terrain(void);
int fc_load_level_section(uint32_t descriptor);
void fc_load_level_grid(uint32_t descriptor);
void fc_build_flight_field(void);
void fc_end_level_terrain(void);
#endif
