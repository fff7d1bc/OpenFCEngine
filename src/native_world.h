#ifndef FC_NATIVE_WORLD_H
#define FC_NATIVE_WORLD_H
#include <stdint.h>

typedef struct { uint32_t first,end; } FcScreenRange;
FcScreenRange fc_screen_range(uint32_t selector);
uint32_t fc_grid_depth(int16_t tl,int16_t tr,int16_t bl,int16_t br);
uint32_t fc_grid_half(uint32_t extent);
uint32_t fc_grid_row(uint32_t offset);

uint32_t fc_lift_height(uint32_t current,uint32_t rate,uint32_t elapsed,int rising);
int fc_lift_reached(uint32_t value,uint32_t stop,int rising);
uint32_t fc_lift_direction(uint32_t level,uint32_t target);
#endif
