/* Independently aimed parts carried by a vehicle or squad. A weapon
   can fire on its owner's clock or wait for an animation event here. */
#include "mounted_part.h"
#include "actor_identity.h"
#include "native_hinge.h"
#include "rewrite_hinge_frame.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/weapons/actor_fire.h"
#include "math/native_angles.h"
#include "math/native_euler.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"

static int16_t signed_half(uint32_t field) {
    return (int16_t)fc_get_u16(field);
}

static void fire(uint32_t part,uint32_t parent,uint32_t elapsed) {
    uint16_t flags=fc_get_u16(part+PC_HINGE_FLAGS);
    uint32_t weapon=part+PC_HINGE_WEAPON;
    switch (fc_hinge_weapon(flags)) {
    case FC_HINGE_DISABLED: return;
    case FC_HINGE_PARENT:
        fc_update_cadence(weapon,elapsed,parent,0,1);
        return;
    case FC_HINGE_COMPONENT: break;
    }
    switch (fc_hinge_fire(flags,fc_get_u8(part+PC_HINGE_LATCH))) {
    case FC_HINGE_PROBE:
        if (!fc_update_cadence(weapon,elapsed,part,parent,!fc_hinge_staged(flags))) return;
        /* The decision may have changed the firing mode. */
        if (!fc_hinge_staged(fc_get_u8(part+PC_HINGE_FLAGS))) return;
        fc_set_u8(part+PC_HINGE_LATCH,FC_HINGE_PENDING);
        fc_clip_select(part+PC_MOTION_ANIMATION,1,1,1);
        break;
    case FC_HINGE_COMMIT:
        fc_set_u8(part+PC_HINGE_LATCH,FC_HINGE_IDLE);
        fc_fire_actor_weapon(weapon,part,parent,1);
        break;
    case FC_HINGE_WAIT: case FC_HINGE_BLOCKED: break;
    }
}

static void animate(uint32_t part,uint32_t elapsed) {
    /* Bit zero belongs to the clip clock. The remaining six-bit events
       can hold the heading and release a waiting shot in the same tick. */
    uint32_t events=fc_clip_step(part,part+PC_MOTION_ANIMATION,elapsed,0)>>1;
    while (events) {
        FcHingeEvent event=fc_hinge_event(events);
        uint32_t flags=part+PC_HINGE_FLAGS;
        if (event.yaw==FC_HINGE_RELEASE)
            fc_set_u16(flags,fc_get_u16(flags)&~FC_HINGE_HOLD_YAW);
        if (event.yaw==FC_HINGE_FREEZE)
            fc_set_u16(flags,fc_get_u16(flags)|FC_HINGE_HOLD_YAW);
        if (event.advance && fc_get_u8(part+PC_HINGE_LATCH)==FC_HINGE_PENDING)
            fc_set_u8(part+PC_HINGE_LATCH,FC_HINGE_READY);
        events>>=FC_EVENT_BITS;
    }
    fc_frame_bounds(part+PC_ACTOR_MODEL,(uint32_t)signed_half(part+PC_MOTION_FRAME));
}

static void turn(uint32_t part,uint32_t axis,uint32_t target,uint32_t elapsed) {
    uint32_t current=(uint32_t)signed_half(part+axis);
    if (current==target) return;
    uint32_t distance=fc_hinge_distance(target,current);
    uint32_t delta=fc_hinge_motion(distance,fc_get_u32(part+PC_HINGE_RATE),elapsed);
    fc_set_u16(part+axis,fc_hinge_angle(current,delta));
}

static void follow_speed(uint32_t part,uint32_t parent,uint32_t elapsed) {
    uint32_t limit=(uint32_t)signed_half(parent+PC_PARENT_BASE_SPEED);
    FcHingeSpeed speed=fc_hinge_speed(limit,fc_get_u32(parent+PC_MOTION_SPEED));
    turn(part,PC_HINGE_PITCH,speed.pitch,elapsed);
    uint32_t pitch=(uint32_t)signed_half(part+PC_HINGE_PITCH);
    /* Pitch rotates only the up and forward columns. */
    unsigned copy=pitch?12:36;
    for (unsigned j=0;j<copy;j+=4)
        fc_set_u32(part+PC_ACTOR_BASIS+j,fc_get_u32(parent+PC_ACTOR_BASIS+j));
    if (!pitch) return;
    uint32_t sine,cosine;
    fc_sincos(pitch,pc_quarter_wave(),&sine,&cosine);
    for (unsigned j=0;j<12;j+=4) {
        FcHingeAxes rotated=fc_hinge_rotate(fc_get_u32(parent+PC_ACTOR_UP+j),
            fc_get_u32(parent+PC_ACTOR_FORWARD+j),sine,cosine);
        fc_set_u32(part+PC_ACTOR_UP+j,rotated.up);
        fc_set_u32(part+PC_ACTOR_FORWARD+j,rotated.forward);
    }
}

static int faces_world(uint32_t part) {
    uint32_t owner=fc_get_u32(part+PC_HINGE_PARENT);
    return (fc_get_u32(owner+PC_PARENT_FLAGS)&FC_HINGE_PARENT_WORLD)!=0;
}

static void aim(uint32_t part,uint32_t parent,uint32_t elapsed,uint16_t flags) {
    uint32_t home=(uint32_t)signed_half(part+PC_HINGE_HOME);
    uint32_t current=(uint32_t)signed_half(part+PC_HINGE_YAW);
    uint32_t yaw=home,pitch=0;
    switch (fc_hinge_aim(fc_get_u8(part+PC_HINGE_SELECTOR),(int16_t)home,flags)) {
    case FC_HINGE_SPIN:
        yaw=fc_hinge_angle(current,FC_HINGE_HALF_TURN);
        break;
    case FC_HINGE_HOLD:
        yaw=current;
        break;
    case FC_HINGE_TRACK: {
        uint32_t target=fc_get_u32(part+PC_HINGE_TARGET);
        if (fc_actor_link(target,part+PC_HINGE_TARGET_ID)!=FC_ACTOR_LINK_MATCH) break;
        /* Aim from the cached centers. Moving the socket earlier in this
           tick changes the position but does not refresh the center. */
        uint32_t x=fc_get_u32(target+PC_ACTOR_BOUND_CENTER)-fc_get_u32(part+PC_ACTOR_BOUND_CENTER);
        uint32_t y=fc_get_u32(target+PC_ACTOR_CENTER_Y)-fc_get_u32(part+PC_ACTOR_CENTER_Y);
        uint32_t z=fc_get_u32(target+PC_ACTOR_CENTER_Z)-fc_get_u32(part+PC_ACTOR_CENTER_Z);
        yaw=(fc_heading(z,x,pc_bearing_knots())>>12)&FC_HINGE_TURN_MASK;
        if (!faces_world(part)) yaw=fc_hinge_angle(yaw,0u-fc_get_u16(parent+PC_PARENT_YAW));
        if (fc_get_u8(part+PC_HINGE_FLAGS)&FC_HINGE_TRACK_PITCH) {
            uint32_t distance=fc_distance_value(fc_hinge_range(x,z).parts);
            pitch=fc_hinge_elevation(fc_heading(distance,y,pc_bearing_knots()));
        }
        break;
    }
    }
    turn(part,PC_HINGE_PITCH,pitch,elapsed);
    if (current!=yaw && (flags&FC_HINGE_LIMIT_YAW)) yaw=fc_hinge_limit_yaw(yaw,home);
    turn(part,PC_HINGE_YAW,yaw,elapsed);
}

static void orient(uint32_t part,uint32_t parent) {
    uint32_t yaw=(uint32_t)signed_half(part+PC_HINGE_YAW);
    uint32_t pitch=(uint32_t)signed_half(part+PC_HINGE_PITCH);
    uint32_t *basis=fc_game_pointer(part+PC_ACTOR_BASIS);
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,pitch,0,pc_quarter_wave());
    if (!faces_world(part))
        fc_transform_points(fc_game_pointer(parent+PC_ACTOR_BASIS),basis,basis,3);
}

void fc_update_mounted_part(uint32_t part,uint32_t elapsed) {
    uint32_t parent=fc_get_u32(part+PC_HINGE_PARENT);
    if (!parent || (int32_t)fc_get_u32(parent+PC_ACTOR_ID)<=0) return;
    fc_model_socket(parent+PC_ACTOR_MODEL,fc_get_u8(part+PC_HINGE_SOCKET),fc_game_pointer(part+PC_ACTOR_X));
    uint16_t flags=fc_get_u16(part+PC_HINGE_FLAGS);
    switch (fc_hinge_pose(flags)) {
    case FC_HINGE_SPEED:
        follow_speed(part,parent,elapsed);
        break;
    case FC_HINGE_FIXED:
        fc_set_u16(part+PC_HINGE_YAW,fc_get_u16(part+PC_HINGE_HOME));
        orient(part,parent);
        break;
    case FC_HINGE_AIM:
        aim(part,parent,elapsed,flags);
        orient(part,parent);
        break;
    }
    /* A new animation frame may change the radius, but its center only
       takes effect on the next tick. */
    uint32_t model=fc_get_u32(part+PC_ACTOR_MODEL);
    uint32_t frame=(uint32_t)signed_half(part+PC_ACTOR_FRAME);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    fc_model_point(fc_game_pointer(part+PC_ACTOR_BASIS),fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(part+PC_ACTOR_BOUND_CENTER));
    for (unsigned j=0;j<12;j+=4)
        fc_set_u32(part+PC_MOTION_DIRECTION+j,fc_get_u32(part+PC_ACTOR_FORWARD+j));
    model=fc_get_u32(part+PC_ACTOR_MODEL);
    if (fc_get_u32(model+PC_MODEL_ANIMATIONS)) animate(part,elapsed);
    fire(part,parent,elapsed);
}
