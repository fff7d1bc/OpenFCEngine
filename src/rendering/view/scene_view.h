#ifndef FC_SCENE_VIEW_H
#define FC_SCENE_VIEW_H
#include <stdint.h>

void fc_prepare_view(unsigned slot,uint32_t actor,uint32_t basis[9]);
void fc_draw_view(unsigned slot,uint32_t actor,const uint32_t basis[9]);
#endif
