/* Class 26. The descriptor supplies its initial mode and clip indices. */
#ifndef FC_REWRITE_PATROL_LAYOUT_H
#define FC_REWRITE_PATROL_LAYOUT_H
#include "rendering/models/rewrite_anim_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"

enum { FC_PATROL_DYING=7 };

enum {
    PC_PATROL_SPEED=132, PC_PATROL_CADENCE=160,
    PC_PATROL_ANIMATION=200, PC_PATROL_FRAME=PC_PATROL_ANIMATION+PC_ANIM_FRAME,
    PC_PATROL_YAW=348, PC_PATROL_REQUESTED_CLIP=350, PC_PATROL_MODE=351, PC_PATROL_FLAGS=352,
    PC_PATROL_ACTION=354, PC_PATROL_ATTACK_CLIP=356, PC_PATROL_SLOW_CLIP=357,
    PC_PATROL_FAST_CLIP=358, PC_PATROL_TURN_CLIP=359
};
#endif
