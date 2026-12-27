#ifndef FC_PLAYER_MOUNTS_H
#define FC_PLAYER_MOUNTS_H
#include <stdint.h>
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"

enum {
    PC_PLAYER_AIM_YAW=190, PC_PLAYER_AIM_PITCH=192, /* actor, signed angles */
    PC_PLAYER_GUN_BASIS=PC_PLAYER_GUN_MODEL+PC_SHAPE_BASIS,
    PC_PLAYER_GUN_ORIGIN=PC_PLAYER_GUN_MODEL+PC_SHAPE_ORIGIN
};

void fc_update_player_mounts(uint32_t proxy,uint32_t elapsed);
void fc_refresh_model_center(uint32_t instance);
#endif
