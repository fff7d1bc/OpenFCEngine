#ifndef FC_RIBBON_H
#define FC_RIBBON_H
#include <stdint.h>

void fc_update_ribbons(uint32_t owner,uint32_t ticks);
void fc_draw_ribbons(uint32_t owner,const void *eye);
#endif
