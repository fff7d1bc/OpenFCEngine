#ifndef FC_WEAPON_BEAM_H
#define FC_WEAPON_BEAM_H
#include "native_dispatchsvc.h"

typedef struct {
    uint32_t origin[3],point[3];
    uint32_t custom;
    uint8_t source_effect;
    int show_hit;
} FcWeaponBeam;

uint32_t fc_beam_definition(unsigned bank,uint32_t config);
uint32_t fc_aim_beam(FcWeaponBeam *beam,enum FcShotSource source,uint32_t weapon,
                     uint32_t config,uint32_t actor,uint32_t target);
void fc_draw_beam(const FcWeaponBeam *beam,enum FcShotSource source);
void fc_apply_weapon_impact(uint32_t source,uint32_t target,uint32_t amount,uint8_t kind);
void fc_fire_weapon_impact(uint32_t weapon,uint32_t actor,const uint32_t origin[3],
                           uint32_t target,uint8_t kind);
#endif
