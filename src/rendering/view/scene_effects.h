#ifndef FC_SCENE_EFFECTS_H
#define FC_SCENE_EFFECTS_H
#include <stdint.h>

void fc_transform_lamp(void);
void fc_cast_model_shadow(uint32_t model);
void fc_draw_strokes(uint32_t strand,const void *eye);
#endif
