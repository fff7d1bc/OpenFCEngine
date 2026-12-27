/* The upper body follows a socket on the walker. Two heavy weapon
   models take their transforms from different joints in its animation. */
#include "player_mounts.h"
#include "rewrite_form_layout.h"
#include "gameplay/actors/actor_identity.h"
#include "gameplay/actors/native_attachment.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "rendering/models/model_joint.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "math/native_math.h"
#include "math/native_vector.h"

static uint32_t signed_field(uint32_t address) {
    return (uint32_t)(int16_t)fc_get_u16(address);
}

void fc_refresh_model_center(uint32_t instance) {
    uint32_t frame=signed_field(instance+PC_SHAPE_FRAME);
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_BOXES);
    fc_model_point(fc_game_pointer(instance+PC_SHAPE_BASIS),fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(instance+PC_SHAPE_X));
}

static void aim_at_target(uint32_t actor,uint32_t player,uint32_t proxy) {
    uint32_t target=fc_get_u32(player+PC_PLAYER_TARGET);
    if (fc_actor_link(target,player+PC_PLAYER_TARGET_ID)==FC_ACTOR_LINK_STALE) {
        fc_set_u32(player+PC_PLAYER_TARGET,0);
        target=0;
    }
    uint32_t pitch=0,yaw=0;
    if (target) {
        uint32_t dx=fc_get_u32(target+PC_ACTOR_BOUND_CENTER)-fc_get_u32(proxy+PC_ACTOR_X);
        uint32_t dy=fc_get_u32(target+PC_ACTOR_CENTER_Y)-fc_get_u32(proxy+PC_ACTOR_Y);
        uint32_t dz=fc_get_u32(target+PC_ACTOR_CENTER_Z)-fc_get_u32(proxy+PC_ACTOR_Z);
        uint32_t distance=fc_distance_value(fc_distance2(dx,dz));
        pitch=fc_attachment_pitch(fc_heading(distance,dy,pc_bearing_knots()));
        yaw=fc_attachment_yaw(fc_heading(dz,dx,pc_bearing_knots()),signed_field(actor+PC_ACTOR_HEADING));
    }
    uint32_t vertical=actor+PC_PLAYER_AIM_PITCH,horizontal=actor+PC_PLAYER_AIM_YAW;
    fc_set_u16(vertical,fc_attachment_step(signed_field(vertical),pitch));
    fc_set_u16(horizontal,fc_attachment_step(signed_field(horizontal),yaw));
}

static void pose_weapons(uint32_t instance,uint32_t player) {
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL);
    uint32_t channels=fc_get_u32(model+PC_MODEL_POSE_CHANNELS);
    uint32_t descriptor=fc_get_u32(model+PC_MODEL_HIERARCHY);
    uint32_t frame=signed_field(instance+PC_SHAPE_FRAME);
    uint32_t left=player+PC_SHOT_PLAYER_MODEL,right=left+PC_SHOT_PLAYER_MODEL_BYTES;
    /* Only the first five descriptors contribute. A terminal descriptor
       ends the chain before publishing a pose, retaining the old mount. */
    uint32_t poses[6][12]={{0}};
    for (unsigned i=0;i<12;i++) poses[0][i]=fc_get_u32(instance+PC_SHAPE_BASIS+4*i);
    for (unsigned part=1;part<=5;part++,descriptor+=PC_MODEL_DESCRIPTOR_BYTES) {
        unsigned depth=fc_get_u8(descriptor+PC_MODEL_SLOT);
        if (depth>=6) break;
        uint32_t local[12];
        fc_joint_pose(descriptor,channels,frame,FC_PLAYER_CHANNELS,local);
        fc_apply_joint(depth?poses[depth-1]:local,local,poses[depth]);
        if (fc_model_last_part(fc_get_u8(descriptor+PC_MODEL_SELECTORS))) break;
        if (part==3 || part==5) {
            uint32_t dest=(part==3?right:left)+PC_SHAPE_BASIS;
            for (unsigned i=0;i<12;i++) fc_set_u32(dest+4*i,poses[depth][i]);
        }
    }
    fc_refresh_model_center(left);
    fc_refresh_model_center(right);
}

static void recoil(uint32_t player,uint32_t elapsed) {
    for (unsigned side=0;side<2;side++) {
        uint32_t timer=player+PC_WEAPON_HEAVY_TIMER+2*side;
        uint32_t remaining=signed_field(timer);
        if ((int32_t)remaining<=0) continue;
        remaining-=elapsed;
        if ((int32_t)remaining<=0) remaining=0;
        else {
            uint32_t model=player+PC_SHOT_PLAYER_MODEL+side*PC_SHOT_PLAYER_MODEL_BYTES;
            uint32_t *position=fc_game_pointer(model+PC_SHAPE_ORIGIN);
            uint32_t offset=fc_attachment_recoil(remaining);
            fc_step(position,fc_game_pointer(model+PC_SHAPE_ORIGIN-12),offset,position,FC_STEP_FULL);
        }
        fc_set_u16(timer,remaining);
    }
}

void fc_update_player_mounts(uint32_t proxy,uint32_t elapsed) {
    uint32_t actor=fc_get_u32(proxy+PC_PROXY_OWNER);
    fc_set_u32(proxy+PC_MOTION_SPEED,fc_get_u32(actor+PC_MOTION_SPEED));
    fc_model_socket(actor+PC_ACTOR_MODEL,0,fc_game_pointer(proxy+PC_ACTOR_X));
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    aim_at_target(actor,player,proxy);

    uint32_t yaw=signed_field(actor+PC_ACTOR_HEADING)+signed_field(actor+PC_PLAYER_AIM_YAW);
    fc_rotate_axes(fc_game_pointer(proxy+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,
                   signed_field(actor+PC_PLAYER_AIM_PITCH),signed_field(actor+PC_ACTOR_FORM_MARKER),
                   pc_quarter_wave());
    for (unsigned i=0;i<3;i++)
        fc_set_u32(proxy+PC_MOTION_DIRECTION+4*i,fc_get_u32(actor+PC_MOTION_DIRECTION+4*i));
    fc_refresh_model_center(proxy+PC_ACTOR_MODEL);
    pose_weapons(proxy+PC_ACTOR_MODEL,player);
    recoil(player,elapsed);
    for (unsigned i=0;i<9;i++)
        fc_set_u32(player+PC_PLAYER_GUN_BASIS+4*i,fc_get_u32(proxy+PC_ACTOR_BASIS+4*i));
    fc_model_socket(proxy+PC_ACTOR_MODEL,2,fc_game_pointer(player+PC_PLAYER_GUN_ORIGIN));
}
