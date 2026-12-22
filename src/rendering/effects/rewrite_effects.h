#ifndef FC_REWRITE_EFFECTS_H
#define FC_REWRITE_EFFECTS_H
#include <stdint.h>

void fc_guest_glow_initialize(void);
void fc_guest_glow_rgb(void);
void fc_guest_glow_update(void);
void fc_guest_particle_budget(void);
void fc_guest_particle_rgb(void);
void fc_guest_particle_initialize(void);
void fc_guest_resume_particle_bounds(void);

#endif
