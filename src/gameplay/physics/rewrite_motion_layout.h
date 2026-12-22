/* Actor offsets shared by walking and hover. Position, transform and
   heading belong to the common actor. Motion is on the player actor,
   velocity on its player record. Avoid substituting one base for the other. */
#ifndef FC_REWRITE_MOTION_LAYOUT_H
#define FC_REWRITE_MOTION_LAYOUT_H

#include "gameplay/actors/rewrite_actor_layout.h"
#include "rendering/models/rewrite_anim_layout.h"

enum {
    PC_MOTION_DIRECTION=120,                /* three signed words */
    PC_MOTION_SPEED=132,                    /* normalized length >> 11 */
    PC_MOTION_FACING_X=160, PC_MOTION_FACING_Y=164, PC_MOTION_FACING_Z=168,
    PC_MOTION_TURN_QUEUED=184,              /* byte, consumed before steering */
    PC_MOTION_FLAGS=185, PC_MOTION_CLIP=186, PC_MOTION_MODE=187,
    PC_MOTION_DELAY=194, PC_MOTION_IDLE=195, /* unsigned step counts */
    PC_MOTION_ANIMATION=200,
    PC_MOTION_DESCRIPTOR=PC_MOTION_ANIMATION+PC_ANIM_CLIP,
    PC_MOTION_FRAME=PC_MOTION_ANIMATION+PC_ANIM_FRAME,
    PC_MOTION_CLIP_INDEX=PC_MOTION_ANIMATION+PC_ANIM_INDEX
};

enum {
    PC_PLAYER_SUPPORT_LATCH=PC_PLAYER_LOSS_MARKER, /* byte, inhibits ledge retry */
    PC_PLAYER_JUMP_FLAGS=223,              /* bit zero selects boosted lift */
    PC_PLAYER_SURFACE_FACTOR=327,          /* signed byte */
    PC_PLAYER_VELOCITY_X=348, PC_PLAYER_VELOCITY_Y=352, PC_PLAYER_VELOCITY_Z=356,
    PC_PLAYER_NORMAL_X=360, PC_PLAYER_NORMAL_Y=364, PC_PLAYER_NORMAL_Z=368 /* ground normal */
};
#endif
