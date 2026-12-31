/* Two weapon models inherit different joints from the same upper body.
   A stale target must be dropped before calculating the new aim. */
#include "record_setup.h"
#include "active_slots.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/combat/native_lock.h"
#include "gameplay/combat/targeting.h"
#include "player_movement.h"
#include "gameplay/player/player_mounts.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "platform/records.h"
#include <assert.h>

_Static_assert(PC_PLAYER_GUN_MODEL==528 && PC_PLAYER_GUN_BASIS==532 &&
               PC_PLAYER_GUN_ORIGIN==568,"mounted gun record");

enum {
    PREVIOUS=TEST_RECORD(0x4000),
    ACTOR=TEST_RECORD(0x5000), PROXY=TEST_RECORD(0x6000), PLAYER=TEST_RECORD(0x7000), TARGET=TEST_RECORD(0x8000),
    MODEL=TEST_RECORD(0x9000), DESCRIPTORS=TEST_RECORD(0xa000), CHANNELS=TEST_RECORD(0xb000),
    BOXES=TEST_RECORD(0xc000), SOCKETS=TEST_RECORD(0xd000),
    FIRST=PLAYER+PC_SHOT_PLAYER_MODEL, SECOND=FIRST+PC_SHOT_PLAYER_MODEL_BYTES
};

static void rig(void) {
    fc_set_u16(0x48b8c8+2*1024,32768); /* cos(0) */
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u32(PROXY+PC_PROXY_OWNER,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_X,1000);
    fc_set_u32(PROXY+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(FIRST,MODEL);
    fc_set_u32(SECOND,MODEL);
    fc_set_u32(MODEL+PC_MODEL_FEATURES,PC_MODEL_ARTICULATED);
    fc_set_u32(MODEL+PC_MODEL_HIERARCHY,DESCRIPTORS);
    fc_set_u32(MODEL+PC_MODEL_POSE_CHANNELS,CHANNELS);
    fc_set_u32(MODEL+PC_MODEL_BOXES,BOXES);
    fc_set_u32(MODEL+PC_MODEL_SHADE,SOCKETS);
    fc_set_u16(SOCKETS+4+2*8,3);
    fc_set_u16(BOXES+PC_BOX_FIRST,2);
    /* Two chains from the same base. The last field indexes a channel
       immediately before this frame instead of using a literal offset. */
    for (unsigned i=0;i<5;i++) {
        uint32_t d=DESCRIPTORS+i*PC_MODEL_DESCRIPTOR_BYTES;
        fc_set_u8(d+PC_MODEL_SLOT,i%3+1);
        fc_set_u8(d+PC_MODEL_SELECTORS,i==4?31:63);
        fc_set_u16(d+PC_MODEL_COMPONENTS,i==4?0xffff:i+1);
    }
    fc_set_u16(CHANNELS-2,5);
}

static void replace_after_tracking(void) {
    fc_set_u8(ACTOR+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u32(ACTOR+FC_LOCK_PLAYER_AIM,65536); /* Pilot aims along X. */
    fc_test_set_active_count(2);
    fc_test_set_active_slot(0,PREVIOUS);
    fc_test_set_active_slot(1,TARGET);
    fc_set_u8(PREVIOUS+PC_ACTOR_TEAM,1);
    fc_set_u8(TARGET+PC_ACTOR_TEAM,1);
    fc_set_u32(PREVIOUS+PC_ACTOR_ID,16);
    fc_set_u32(TARGET+PC_ACTOR_ID,17);
    fc_set_u32(PREVIOUS+PC_ACTOR_X,1000+32768);
    fc_set_u32(TARGET+PC_ACTOR_X,1000+65536);
    fc_acquire_target(ACTOR,FC_LOCK_AUTOMATIC);
    assert(fc_get_u32(PLAYER+PC_PLAYER_TARGET)==PREVIOUS);
    fc_acquire_target(ACTOR,FC_LOCK_CYCLE);
    fc_tick_target(ACTOR,8);
    assert(fc_get_u32(PLAYER+PC_PLAYER_TARGET)==TARGET);
    assert(fc_get_u32(PLAYER+PC_PLAYER_TARGET_ID)==17);
    assert(fc_get_u32(PLAYER+PC_PLAYER_EXCLUDE)==PREVIOUS);

    /* Reuse the slot between turns. Mounts run before the next retention
       check. A new occupant with the same low word would turn them around. */
    fc_set_u32(TARGET+PC_ACTOR_ID,0x10011);
    fc_set_u32(TARGET+PC_ACTOR_CENTER_Z,0u-65536);
}

int main(void) {
    assert(fc_test_world_begin());
    rig();
    replace_after_tracking();
    fc_update_player_mounts(PROXY,8);
    assert(!fc_get_u32(PLAYER+PC_PLAYER_TARGET));
    assert(fc_get_u32(PLAYER+PC_PLAYER_TARGET_ID)==17);
    assert(fc_get_u32(PLAYER+PC_PLAYER_EXCLUDE)==PREVIOUS);
    assert(!fc_get_u16(ACTOR+PC_PLAYER_AIM_YAW));
    assert(fc_get_u32(PROXY+PC_ACTOR_X)==1000);
    assert(fc_get_u32(PLAYER+PC_PLAYER_GUN_ORIGIN)==1000+3*16);
    assert(fc_get_u32(FIRST+PC_SHAPE_ORIGIN)==1000+(4+5)*16);
    assert(fc_get_u32(SECOND+PC_SHAPE_ORIGIN)==1000+(1+2+3)*16);
    assert(fc_get_u32(FIRST+PC_SHAPE_X)==1000+(4+5+2)*16);

    fc_set_u32(ACTOR+PC_ACTOR_X,1100);
    fc_set_u8(DESCRIPTORS+4*PC_MODEL_DESCRIPTOR_BYTES+PC_MODEL_SELECTORS,0xff);
    fc_set_u16(PLAYER+PC_WEAPON_HEAVY_TIMER,8);
    fc_set_u16(PLAYER+PC_WEAPON_HEAVY_TIMER+2,24);
    fc_update_player_mounts(PROXY,8);
    assert(fc_get_u32(FIRST+PC_SHAPE_ORIGIN)==1000+(4+5)*16);
    assert(fc_get_u32(SECOND+PC_SHAPE_ORIGIN)==1100+(1+2+3)*16);
    assert(!fc_get_u16(PLAYER+PC_WEAPON_HEAVY_TIMER));
    assert(fc_get_u16(PLAYER+PC_WEAPON_HEAVY_TIMER+2)==16);
    assert((int32_t)fc_get_u32(SECOND+PC_SHAPE_ORIGIN+8)==-128);
    /* The recoil moves the origin after aiming. The old center remains
       visible until the next refresh. */
    assert(!fc_get_u32(SECOND+PC_SHAPE_Z));
    fc_refresh_model_center(SECOND);
    assert((int32_t)fc_get_u32(SECOND+PC_SHAPE_Z)==-128);
    fc_game_storage_end();
    return 0;
}
