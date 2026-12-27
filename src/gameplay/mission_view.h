#ifndef FC_MISSION_VIEW_H
#define FC_MISSION_VIEW_H
#include <stdint.h>

void fc_trigger_exit(uint32_t actor);
void fc_flash_range(const volatile uint32_t point[3]);
void fc_view_fade(unsigned slot,int full_width);
void fc_single_view(void);
void fc_split_view(void);

#endif
