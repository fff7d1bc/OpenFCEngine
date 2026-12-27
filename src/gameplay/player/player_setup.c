/* Player controls and initial camera pose share one record per actor. */
#include "gameplay/player/player_mounts.h"
#include "player_setup.h"
#include "camera_options.h"
#include "native_recovery.h"
#include "rewrite_form_layout.h"
#include "vitals.h"
#include "input/native_action.h"
#include "gameplay/physics/floor.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "rendering/view/camera.h"
#include "platform/records.h"

void fc_player_spawn(uint32_t source,uint32_t actor) {
    fc_prepare_camera_heights();
    uint16_t heading=fc_get_u16(source+0x24);
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    FcRespawnPose pose=fc_respawn_pose((int16_t)heading);
    fc_set_u16(actor+PC_ACTOR_HEADING,pose.heading);
    fc_set_u8(player+PC_PLAYER_REQUESTED_FORM,pose.alternate);
    fc_set_u8(player+PC_PLAYER_FORM,pose.alternate);
    fc_set_u16(actor+0xb2,0);
    fc_set_u16(actor+0xb4,0);

    unsigned slot=(int8_t)fc_get_u8(player+PC_PLAYER_INDEX);
    if (slot<2) {
        uint32_t session=fc_get_u32(PC_SESSION);
        for (unsigned i=0;i<FC_WEAPON_SLOTS;i++) {
            uint8_t id=fc_get_u8(session+pc_session_weapon_offset(slot,i));
            fc_set_u8(pc_weapon_id(player,i),id);
        }
    }
    fc_set_u16(player+0xa0,0);
    fc_set_u8(player+PC_PLAYER_FORM_DIRECTION,0);
    fc_set_u32(player+PC_PLAYER_FORM_BLEND,0);
    fc_set_u32(player+0x44,FC_INPUT_CAMERA);
    fc_set_u32(player+0x48,2);
    fc_camera_options camera=fc_camera_for_player(slot);
    unsigned mode=fc_camera_start(camera);
    fc_set_u8(player+0xa4,mode);
    fc_set_u16(player+0xa8,0);
    fc_set_u16(player+PC_PLAYER_EFFECT_TIME,0);
    fc_set_u32(player+PC_PLAYER_TARGET,0);
    fc_set_u16(player+0xae,900);

    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_ACTOR_X+4*i,fc_get_u32(source+8+4*i));
    uint32_t floor=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,NULL);
    fc_set_u32(actor+PC_ACTOR_Y,floor);

    /* Initial latch states are released, with a separate repeat value. */
    fc_set_u32(player+0x34,FC_INPUT_CHANGE_TARGET);
    fc_set_u32(player+0x38,2);
    fc_set_u32(player+0x4c,FC_PLAYER_SPECIAL);
    fc_set_u32(player+0x50,2);
    fc_set_u8(player+PC_WEAPON_LATCH,3);
    fc_set_u32(player+PC_PLAYER_ACTIONS,0);
    fc_set_u32(player+0x31c,FC_INPUT_MAP);
    fc_set_u32(player+PC_PLAYER_MAP_STATE,2);
    fc_set_u8(player+PC_PLAYER_SUPPRESS_INPUT,0);
    fc_set_u32(player+0x3c,FC_PLAYER_USE);
    fc_set_u32(player+0x40,2);
    fc_reset_meter(pc_player_meter(player,0));
    fc_set_u16(actor+PC_PLAYER_AIM_YAW,0);
    fc_set_u16(actor+PC_PLAYER_AIM_PITCH,0);
    /* Regions can load after the player. Keep a restricted request for
       the first ordinary view update, but seed an unrestricted pose. */
    fc_start_camera(actor,mode<FC_CAMERA_CROWD?mode:fc_camera_outside(camera));
}

static void mission_camera(uint32_t player,uint8_t mode) {
    if (fc_camera_custom_controls() &&
        !fc_camera_for_player(fc_get_u8(player+PC_PLAYER_INDEX)).allow_mission) return;
    fc_set_u8(player+164,mode);
    fc_set_u8(player+167,1);
    fc_set_u8(player+166,1);
    fc_set_u16(player+170,0);
    fc_set_u16(player+174,900);
}

/* Consumed commands are removed in place, even when the player chose to
   ignore the requested view. Revisit the shifted command at that slot. */
void fc_player_requests(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t command=fc_get_u8(slot),value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        switch (command) {
        case 0: return;
        case 95: fc_set_u32(player+PC_PLAYER_TARGET,0); break;
        case 96: {
            uint32_t key=fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_SHAKE;
            fc_set_u16(key,fc_get_u16(key)+(value<<7));
            break;
        }
        case 97: mission_camera(player,value); break;
        case 98:
            if (!fc_get_u8(player+PC_PLAYER_FORM_DIRECTION)) fc_set_u8(player+PC_PLAYER_REQUESTED_FORM,value);
            break;
        default: i++; continue;
        }
        fc_remove_message(actor,i);
    }
}
