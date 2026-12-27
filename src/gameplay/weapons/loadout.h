#ifndef FC_WEAPON_LOADOUT_H
#define FC_WEAPON_LOADOUT_H
#include <stdint.h>

int fc_load_player_ammo(uint32_t actor);
void fc_begin_area_weapons(void);
void fc_end_area_weapons(void);
void fc_sweep_area_weapons(void);
uint32_t fc_reserve_pulse(uint32_t owner,unsigned slot);
void fc_release_pulse(uint32_t state);

#endif
