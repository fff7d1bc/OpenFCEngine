/* Forces are signed 16.16 values. Keep the fractional bits through drag,
   slope correction and contact response. Walking and hover integrate
   these forces at different points in their movement cycles. */
#include "player_forces.h"
#include "native_locomotion.h"
#include "native_movement.h"
#include "rewrite_form_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "platform/records.h"

static void measure_players(uint32_t actor) {
    if (fc_get_u32(PC_PLAYER_COUNT)!=2) return;
    if (fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)) return;
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t slot=(int8_t)fc_get_u8(player+PC_PLAYER_INDEX);
    uint32_t other=fc_get_u32(PC_PLAYER_ACTORS+4*fc_other_slot(slot));
    uint32_t dx=fc_get_u32(other+PC_ACTOR_X)-fc_get_u32(actor+PC_ACTOR_X);
    uint32_t dz=fc_get_u32(other+PC_ACTOR_Z)-fc_get_u32(actor+PC_ACTOR_Z);
    fc_set_u32(PC_PLAYER_SEPARATION,fc_distance_value(fc_distance2(dx,dz)));
}

static void directional_force(uint32_t actor,uint32_t speed,uint32_t strafe,uint32_t diagonal,
                              volatile uint32_t force[3]) {
    if (!speed) {
        force[0]=0;
        force[2]=0;
        return;
    }
    uint32_t x=fc_get_u32(actor+PC_MOTION_FACING_X);
    uint32_t z=fc_get_u32(actor+PC_MOTION_FACING_Z);
    FcMotionRequest request=fc_motion_request(x,z,speed,strafe,diagonal);
    force[0]=request.force_x;
    force[2]=request.force_z;
}

void fc_hover_force(uint32_t actor,uint32_t speed,uint32_t strafe,uint32_t diagonal,
                    volatile uint32_t force[3]) {
    directional_force(actor,speed,strafe,diagonal,force);
    measure_players(actor);
}

static uint32_t surface_factor(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    return (int8_t)fc_get_u8(player+PC_PLAYER_SURFACE_FACTOR);
}

static void on_ground(uint32_t actor,uint32_t player,volatile uint32_t force[3]) {
    uint32_t normal[]={fc_get_u32(player+PC_PLAYER_NORMAL_X),fc_get_u32(player+PC_PLAYER_NORMAL_Z)};
    uint32_t up=fc_get_u32(player+PC_PLAYER_NORMAL_Y);
    uint32_t slope=fc_planar(normal);
    fc_scale_point(normal,fc_slope_strength(slope),FC_SCALE_XY);
    FcSupport ground=fc_slope_support(normal[0],up,normal[1],surface_factor(actor));
    force[0]+=fc_fixed_product(ground.support,ground.x);
    force[1]+=fc_fixed_product(ground.support,ground.y);
    force[2]+=fc_fixed_product(ground.support,ground.z);
    force[0]+=fc_horizontal_drag(fc_get_u32(player+PC_PLAYER_VELOCITY_X),ground.drag);
    force[1]+=fc_vertical_drag(fc_get_u32(player+PC_PLAYER_VELOCITY_Y));
    force[2]+=fc_horizontal_drag(fc_get_u32(player+PC_PLAYER_VELOCITY_Z),ground.drag);
}

void fc_walk_force(uint32_t actor,uint32_t speed,uint32_t strafe,uint32_t diagonal,
                   volatile uint32_t force[3]) {
    directional_force(actor,speed,strafe,diagonal,force);
    uint32_t surface=surface_factor(actor);
    if (surface) {
        force[0]=fc_surface_request(force[0],surface);
        force[2]=fc_surface_request(force[2],surface);
    }
    measure_players(actor);
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if ((fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE) ||
        fc_unsupported_action(fc_get_u8(actor+PC_MOTION_MODE))) {
        force[0]-=fc_fixed_product(fc_get_u32(player+PC_PLAYER_VELOCITY_X),0x666);
        force[2]-=fc_fixed_product(fc_get_u32(player+PC_PLAYER_VELOCITY_Z),0x666);
    } else {
        on_ground(actor,player,force);
    }
    force[1]-=0x9800;
}

static FcVector vector_from(uint32_t field) {
    return (FcVector){fc_get_u32(field),fc_get_u32(field+4),fc_get_u32(field+8)};
}

static void cancel_inward_motion(uint32_t pending,uint32_t velocity) {
    FcVector push=vector_from(pending);
    if (fc_normalize(&push,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)))) {
        fc_set_u32(pending,push.x);
        fc_set_u32(pending+4,push.y);
        fc_set_u32(pending+8,push.z);
    }
    uint32_t projected=fc_dot(vector_from(pending),vector_from(velocity)).sum;
    uint32_t *motion=fc_game_pointer(velocity);
    fc_step(motion,fc_game_pointer(pending),0u-projected,motion,FC_STEP_FULL);
}

int fc_apply_player_push(uint32_t actor,volatile uint32_t force[3]) {
    static const FcImpulseOps vectors={fc_get_u32,fc_set_u32};
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t pending=player+PC_PLAYER_PUSH_X;
    uint32_t velocity=player+PC_PLAYER_VELOCITY_X;
    uint32_t x=fc_get_u32(pending);
    if (!x && !fc_get_u32(pending+4) && !fc_get_u32(pending+8)) return 0;
    if (fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE)
        fc_impulse_airborne(&vectors,pending,x);

    /* A form or surface penalty applies after the airborne reduction.
       The shove itself still belongs to the player who received it. */
    uint32_t live=fc_get_u32(actor+PC_ACTOR_PLAYER);
    int reduced=fc_get_u8(live+PC_PLAYER_FORM) || fc_get_u8(live+PC_PLAYER_SURFACE_FACTOR);
    for (unsigned i=0;i<3;i++) {
        FcImpulseForce axis=fc_impulse_force(&vectors,pending+4*i,force+i,reduced);
        force[i]=axis.sum;
    }
    cancel_inward_motion(pending,velocity);
    FcImpulseZ z=fc_impulse_damp(&vectors,pending,velocity);
    fc_set_u32(velocity+8,z.remaining);
    return 1;
}
