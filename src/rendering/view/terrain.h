#ifndef FC_TERRAIN_VIEW_H
#define FC_TERRAIN_VIEW_H
#include <stdint.h>

/* Both the game and the expanded display own a five-by-five table and
   the corresponding camera basis. Section coordinates are Z before X. */
void fc_prepare_terrain(uint32_t z,uint32_t x,uint32_t table,uint32_t basis[9]);
void fc_draw_terrain(uint32_t z,uint32_t x,uint32_t table,const uint32_t basis[9]);
void fc_terrain_section_effects(uint32_t section);
/* Tactical tiles and the perspective view share the same material binding. */
void fc_tactical_material(uint32_t packet,uint32_t section,uint32_t command,uint32_t tile,
                          const uint16_t xy[8]);

#endif
