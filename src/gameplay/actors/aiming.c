/* Moving guns and other components aim after the firing decision. The
   gun may use its weapon's target or search independently of the weapon. */
#include "aiming.h"
#include "native_linkstate.h"
#include "rewrite_component_layout.h"
#include "rewrite_linkstate.h"
#include "gameplay/combat/actor_search.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/combat/native_cadence.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/scripts/actor_inbox.h"
#include "math/native_angles.h"
#include "math/native_euler.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"
#include "platform/records.h"

static int16_t signed_half(uint32_t field) {
    return (int16_t)fc_get_u16(field);
}

static void pose_commands(uint32_t actor) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t command=fc_get_u8(slot),value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        if (!command) break;
        switch (fc_pose_command(command)) {
        case FC_POSE_AIM:
            fc_set_u8(actor+PC_COMPONENT_FIELD,fc_pose_field(command));
            fc_set_u16(actor+PC_COMPONENT_VALUE,value);
            break;
        case FC_POSE_ENABLE: {
            uint8_t flags=fc_get_u8(actor+PC_COMPONENT_FLAGS);
            fc_set_u8(actor+PC_COMPONENT_FLAGS,fc_pose_enable(flags,value,FC_INBOX_SIZE));
            break;
        }
        case FC_POSE_MODEL:
            if (fc_pose_model_slot(fc_get_u8(actor+PC_ACTOR_CLASS),value,FC_INBOX_SIZE)) {
                uint32_t model=fc_get_u32(pc_component_model(actor,value));
                fc_bind_model(actor+PC_ACTOR_MODEL,model,fc_get_u32(actor+PC_ACTOR_FLAGS));
            }
            break;
        case FC_POSE_SKIP:
            i++;
            continue;
        }
        fc_remove_message(actor,i);
    }
}

void fc_place_aiming_center(uint32_t actor) {
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t table=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    uint32_t frame=(uint32_t)signed_half(actor+PC_COMPONENT_FRAME);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(pc_contact_boxes(table,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static uint32_t scan_range(uint32_t actor) {
    return fc_pose_scan_range(signed_half(actor+PC_COMPONENT_RANGE));
}

/* The scan fires at zero. The firing controller has a separate countdown
   and requests a new search only below zero. */
static void scan(uint32_t actor,uint8_t field,uint32_t elapsed) {
    uint32_t timer=actor+PC_COMPONENT_COUNTDOWN;
    uint16_t remaining=fc_pose_countdown(fc_get_u16(timer),elapsed);
    fc_set_u16(timer,remaining);
    if (!fc_pose_scan_due((int16_t)remaining)) return;
    uint32_t value=(uint32_t)signed_half(actor+PC_COMPONENT_VALUE);
    uint32_t target=fc_find_target(actor,(FcTargetQuery){field,value,1,scan_range(actor),0xffff0000u,0});
    fc_set_u32(actor+PC_COMPONENT_SCAN_TARGET,target);
    fc_set_u16(timer,FC_POSE_SCAN_PERIOD);
    if (target) fc_set_u32(actor+PC_COMPONENT_SCAN_ID,fc_get_u32(target+PC_ACTOR_ID));
}

typedef struct {
    uint32_t yaw,pitch;
} Aim;

static Aim target_angles(uint32_t actor,uint32_t elapsed,int independent) {
    uint32_t target,generation;
    if (independent) {
        uint8_t field=fc_get_u8(actor+PC_COMPONENT_FIELD);
        if (!field) return (Aim){fc_pose_reverse(fc_get_u16(actor+PC_COMPONENT_YAW)),0};
        scan(actor,field,elapsed);
        target=fc_get_u32(actor+PC_COMPONENT_SCAN_TARGET);
        generation=fc_get_u32(actor+PC_COMPONENT_SCAN_ID);
    } else {
        target=fc_get_u32(actor+PC_COMPONENT_TARGET);
        generation=fc_get_u32(actor+PC_COMPONENT_TARGET_ID);
    }
    Aim home={(uint32_t)signed_half(actor+PC_COMPONENT_HOME),0};
    if (!target || !fc_cadence_same_generation(fc_get_u32(target+PC_ACTOR_ID),generation)) return home;
    uint32_t offset[3];
    for (unsigned i=0;i<3;i++) {
        uint32_t axis=PC_ACTOR_BOUND_CENTER+4*i;
        offset[i]=fc_get_u32(target+axis)-fc_get_u32(actor+axis);
    }
    if (independent) {
        FcPoseDistance range=fc_pose_distance(fc_vector_length(offset),
            fc_get_u32(actor+PC_COMPONENT_VOLUME_RADIUS),fc_get_u32(target+PC_COMPONENT_VOLUME_RADIUS),
            scan_range(actor));
        if (!range.in_range) return home;
    }
    uint32_t bearing=fc_heading(offset[2],offset[0],pc_bearing_knots());
    Aim aim={(bearing>>12)&4095,0};
    if (fc_get_u8(actor+PC_COMPONENT_FLAGS)&FC_POSE_AIM_PITCH) {
        FcPoseRange horizontal=fc_pose_range(offset[0],offset[2]);
        uint32_t distance=horizontal.main+horizontal.side_term;
        aim.pitch=fc_pose_pitch(fc_heading(distance,offset[1],pc_bearing_knots()));
    }
    return aim;
}

static uint32_t movement(uint32_t actor,uint32_t elapsed) {
    return fc_pose_movement(signed_half(actor+PC_COMPONENT_RATE),elapsed);
}

static void rotate(uint32_t actor,uint32_t yaw,uint32_t pitch,uint32_t roll) {
    uint32_t basis=actor+PC_ACTOR_BASIS;
    fc_rotate_axes(fc_game_pointer(basis),FC_WORLD_ROTATION,yaw,pitch,roll,pc_quarter_wave());
    fc_wreckage_rotation(basis,yaw,pitch,roll);
    fc_place_aiming_center(actor);
}

static void spin(uint32_t actor,uint32_t elapsed) {
    uint32_t yaw=(fc_get_u16(actor+PC_COMPONENT_YAW)+movement(actor,elapsed))&4095;
    fc_set_u16(actor+PC_COMPONENT_YAW,yaw);
    uint32_t axis=(uint32_t)signed_half(actor+PC_COMPONENT_SPIN_ANGLE);
    rotate(actor,axis,0,yaw);
}

static void track(uint32_t actor,uint32_t elapsed,Aim target) {
    uint32_t yaw=(uint32_t)signed_half(actor+PC_COMPONENT_YAW);
    uint32_t pitch=(uint32_t)signed_half(actor+PC_COMPONENT_PITCH);
    if (yaw!=target.yaw && (fc_get_u8(actor+PC_COMPONENT_FLAGS)&FC_POSE_LIMIT_YAW)) {
        uint32_t home=(uint32_t)signed_half(actor+PC_COMPONENT_HOME);
        target.yaw=fc_pose_limit_yaw(home,target.yaw).yaw;
    }
    if (yaw==target.yaw && pitch==target.pitch) return;
    uint32_t step=movement(actor,elapsed);
    if (yaw!=target.yaw) {
        yaw=fc_pose_advance(yaw,fc_angle_arc(yaw,target.yaw),step)&4095;
        fc_set_u16(actor+PC_COMPONENT_YAW,yaw);
    }
    if (pitch!=target.pitch) {
        pitch=fc_pose_advance(pitch,fc_angle_arc(pitch,target.pitch),step)&4095;
        fc_set_u16(actor+PC_COMPONENT_PITCH,pitch);
    }
    rotate(actor,yaw,pitch,0);
    for (unsigned i=0;i<12;i+=4)
        fc_set_u32(actor+PC_COMPONENT_DIRECTION+i,fc_get_u32(actor+PC_COMPONENT_FORWARD+i));
}

void fc_advance_aiming_component(uint32_t actor,uint32_t elapsed) {
    /* A command may supply the model. A model without a weapon can
       still turn and animate. Firing may change the flags and target. */
    pose_commands(actor);
    if (!fc_get_u32(actor+PC_ACTOR_MODEL)) return;
    uint32_t weapon=actor+PC_COMPONENT_CADENCE;
    if (fc_get_u32(weapon+PC_CADENCE_CONFIG)) fc_update_cadence(weapon,elapsed,actor,0,1);
    switch (fc_pose_action(fc_get_u8(actor+PC_COMPONENT_FLAGS))) {
    case FC_POSE_HOLD: break;
    case FC_POSE_SPIN: spin(actor,elapsed); break;
    case FC_POSE_CADENCE: track(actor,elapsed,target_angles(actor,elapsed,0)); break;
    case FC_POSE_SCAN: track(actor,elapsed,target_angles(actor,elapsed,1)); break;
    }
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    if (model && fc_get_u32(model+PC_COMPONENT_MODEL_ANIM)) {
        fc_clip_step(actor,actor+PC_COMPONENT_ANIMATION,elapsed,0);
        fc_frame_bounds(actor+PC_ACTOR_MODEL,(uint32_t)signed_half(actor+PC_COMPONENT_ANIM_FRAME));
    }
}
