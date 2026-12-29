#ifndef FC_MISSION_VIEW_H
#define FC_MISSION_VIEW_H
#include <stdint.h>

int fc_pause_view(void);

/* Linked mission and player fixtures. */
void fc_trigger_exit(uint32_t actor);
void fc_view_fade(unsigned slot,int full_width);
void fc_run_world_tick(void);

#endif
