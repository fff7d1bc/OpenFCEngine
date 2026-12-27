#ifndef FC_PLAYER_STEP_H
#define FC_PLAYER_STEP_H
#include "player_ground.h"
#include "player_forces.h"
#include "native_locomotion.h"
#include "native_movement.h"
#include "rewrite_form_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/player_contact.h"
#include "gameplay/physics/player_surface.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

/* A player keeps the same actor across both forms. The pilot record can
   change when moving platforms or terrain trigger a gameplay response. */
static inline void face_heading(uint32_t actor) {
    uint32_t heading=fc_get_u16(actor+PC_ACTOR_HEADING)&0xfff;
    fc_set_u16(actor+PC_ACTOR_HEADING,heading);
    fc_sincos(heading,pc_quarter_wave(),fc_game_pointer(actor+PC_MOTION_FACING_X),
              fc_game_pointer(actor+PC_MOTION_FACING_Z));
}

static inline FcVector advance_position(uint32_t actor,uint32_t player) {
    FcVector previous={fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Y),
                       fc_get_u32(actor+PC_ACTOR_Z)};
    for (unsigned i=0;i<3;i++) {
        uint32_t coord=actor+PC_ACTOR_X+4*i;
        uint32_t speed=fc_get_u32(player+PC_PLAYER_VELOCITY_X+4*i);
        fc_set_u32(coord,fc_get_u32(coord)+fc_shift_signed(speed,8));
    }
    fc_clamp_to_map(actor+PC_ACTOR_X);
    return previous;
}

static inline void apply_support(uint32_t actor,uint32_t support,uint32_t material) {
    fc_carry_player(actor,support);
    fc_set_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_SURFACE_FACTOR,0);
    fc_set_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_FORM_BLOCKED,0);
    material&=~0xc0u;
    if (material) fc_step_on_surface(actor,material);
}

/* An actor may push the player into a wall in this same step. */
static inline void resolve_contacts(uint32_t actor) {
    uint32_t hits=fc_player_contacts(actor);
    fc_sweep_player(actor,hits);
}

static inline void publish_movement(uint32_t actor,uint32_t player) {
    uint32_t *direction=fc_game_pointer(actor+PC_MOTION_DIRECTION);
    for (unsigned i=0;i<3;i++) direction[i]=fc_get_u32(player+PC_PLAYER_VELOCITY_X+4*i);
    uint32_t speed=fc_shift_signed(fc_guidance(direction),11);
    fc_set_u32(actor+PC_MOTION_SPEED,speed);
    if (!speed)
        for (unsigned i=0;i<3;i++) direction[i]=fc_get_u32(actor+PC_MOTION_FACING_X+4*i);
}
#endif
