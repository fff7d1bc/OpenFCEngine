#ifndef FC_WEAPON_LOADOUT_H
#define FC_WEAPON_LOADOUT_H
#include <stdint.h>

/* A failed setup reports the original player index and missing menu ID. */
typedef struct { uint16_t ok; uint8_t side,id; } FcAmmoLoad;
_Static_assert(sizeof(FcAmmoLoad)==4 && _Alignof(FcAmmoLoad)==2,"ammo load result");

FcAmmoLoad fc_load_player_ammo(uint32_t actor);

#endif
