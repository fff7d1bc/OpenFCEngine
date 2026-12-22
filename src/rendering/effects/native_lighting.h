#ifndef FC_NATIVE_LIGHTING_H
#define FC_NATIVE_LIGHTING_H
#include <stdint.h>

/* Fixed point sample and palette contracts from the PC material and
 * surface channel lists. */
uint32_t fc_palette_phase(uint32_t rate,uint32_t clock);
typedef struct { uint32_t byte,bias; } FcTint;
FcTint fc_palette_value(unsigned lo,unsigned hi,uint32_t phase);
uint32_t fc_channel_delta(int16_t rate,uint32_t time);
uint32_t fc_channel_index(uint32_t sample,unsigned count);
uint32_t fc_grid_decay(uint32_t time,unsigned carry);
uint32_t fc_grid_fold(unsigned remaining,unsigned peak);
uint32_t fc_grid_level(uint32_t folded,uint32_t baseline,unsigned shift);
/* Four adjacent cells. A reset sets the countdown to twice its peak.
 * The reflected countdown and brightness retain all 32 bits until
 * the renderer writes the low brightness byte. */
typedef struct { uint8_t remaining[4],peak[4]; } FcGridSamples;
typedef struct { uint32_t folded[4],brightness[4]; } FcGridLevels;
FcGridLevels fc_grid_countdown(FcGridSamples cells,uint8_t base,uint8_t shift);
uint32_t fc_grid_pulse(uint32_t sample,unsigned base);
typedef struct { uint32_t phase,offset,remainder; } FcUv;
FcUv fc_uv_offset(uint32_t rate,uint32_t time);
#endif
