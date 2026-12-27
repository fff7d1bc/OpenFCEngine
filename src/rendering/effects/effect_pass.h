#ifndef FC_EFFECT_PASS_H
#define FC_EFFECT_PASS_H
#include <stdint.h>

void fc_tick_effects(uint32_t delta);
void fc_draw_effects(unsigned slot);
void fc_update_bolts(uint32_t delta);
void fc_draw_bolts(const void *eye);
void fc_draw_strands(const void *eye);
void fc_update_fragments(uint32_t first,uint32_t delta);
void fc_remove_fragments(uint32_t first);
void fc_draw_fragments(uint32_t first,const void *eye);
#endif
