#ifndef FC_ANIMATION_CHANNELS_H
#define FC_ANIMATION_CHANNELS_H
#include <stdint.h>

/* Lists share the lifetime of the loaded models and map sections. */
enum {
    PC_MODEL_PALETTES=0x4a057c, PC_MODEL_SURFACES=0x4a0580,
    PC_TERRAIN_MATERIALS=0x50dc50, PC_CHANNEL_BYTES=16
};

/* Material updates age the 16 by 16 light grid. Both views sample
   the same countdown and peak arrays without advancing them. */
enum {
    PC_GRID_SAMPLE_COUNT=256,
    PC_GRID_REMAINING=0x4a3b08, PC_GRID_PEAKS=PC_GRID_REMAINING+PC_GRID_SAMPLE_COUNT,
    PC_GRID_CLOCK=PC_GRID_PEAKS+PC_GRID_SAMPLE_COUNT, PC_GRID_DYNAMIC=PC_GRID_CLOCK+1
};

void fc_tick_materials(uint32_t elapsed);
void fc_tick_surfaces(uint32_t elapsed);
#endif
