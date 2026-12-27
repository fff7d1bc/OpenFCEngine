/* A transformation has two synchronized animation instances, separate
   weapon and movement input, and inclusive endpoints. */
#include "record_setup.h"
#include "gameplay/player/player_form.h"
#include "gameplay/player/player_motion.h"
#include "gameplay/player/native_form.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/player_contact.h"
#include "rendering/models/animation.h"
#include "audio/game_audio.h"
#include "platform/records.h"
#include <assert.h>

enum { ACTOR=TEST_RECORD(0x5000), PLAYER=TEST_RECORD(0x6000), PROXY=TEST_RECORD(0x7000), FOCUS=TEST_RECORD(0x8000) };
static unsigned clips,advances,bounds,refreshes,feedback,ended,dismissed;
static uint32_t movement,form;

void fc_retire_actor(uint32_t body) {
    assert(body==FOCUS);
    /* The guide is still selected when retirement begins. A callback
       can rewrite both fields before the player consumes the press. */
    assert(fc_get_u32(PC_ACTIVATION_CENTER)==body && !fc_get_u32(PLAYER+PC_PLAYER_MAP_STATE));
    fc_set_u32(PC_ACTIVATION_CENTER,PROXY);
    fc_set_u32(PLAYER+PC_PLAYER_MAP_STATE,2);
    ++dismissed;
}
uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    int body=clips++&1;
    assert(state==(body?ACTOR+PC_MOTION_ANIMATION:PROXY+PC_PROXY_ANIMATION));
    assert(!flags && (request==1 || request==UINT32_MAX));
    if (request==UINT32_MAX) assert(index==(body?12u:2u));
    return 0;
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    int body=advances++&1;
    assert(actor==ACTOR && !selector && elapsed==fc_get_u32(PLAYER+PC_PLAYER_FORM_BLEND));
    assert(state==(body?ACTOR+PC_MOTION_ANIMATION:PROXY+PC_PROXY_ANIMATION));
    return 0;
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    assert(!frame && instance==((bounds++&1)?ACTOR:PROXY)+PC_ACTOR_MODEL);
}
void fc_sound_event(uint32_t command,uint32_t actor) {
    assert(command==42 && actor==ACTOR);
    ++feedback;
}
void fc_follow_sound(uint32_t command,uint32_t actor) {
    assert(command==255 && actor==ACTOR);
    ++ended;
}
void fc_refresh_player_shape(uint32_t actor,uint32_t blend) {
    assert(actor==ACTOR && blend<=65536);
    ++refreshes;
}
uint32_t fc_hover_player(uint32_t actor,uint32_t elapsed,uint32_t steps,uint32_t actions) {
    assert(actor==ACTOR && elapsed && steps==1);
    movement=actions;
    form=1;
    return 27;
}
uint32_t fc_walk_player(uint32_t actor,uint32_t steps,uint32_t actions) {
    assert(actor==ACTOR && steps==1);
    movement=actions;
    form=0;
    return 42;
}

static void check_action_masks(void) {
    for (unsigned i=0;i<65536;i++) {
        uint32_t actions=(i<<16)|0xa55au;
        FcFormInput input=fc_form_input(actions,0);
        assert(input.local==actions && input.toggle==((actions&0x02800000)==0x02800000));
        input=fc_form_input(actions,0x80);
        assert(!input.local && !input.toggle);
        uint32_t expected=(actions&0x300000)==0x300000?actions&~0x300000u:actions;
        assert(fc_mover_actions(actions)==expected);
    }
    assert(FC_FORM_RETAIN==0x054c0000 && FC_FORM_LIMITED==0x000c0000);
    for (unsigned i=0;i<256;i++) {
        FcFormAnimation idle=fc_form_idle(i);
        assert(idle.proxy==(i==1) && idle.body==(i==1?13u:0u));
    }
}

int main(void) {
    check_action_masks();
    assert(fc_test_world_begin());
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u32(ACTOR+PC_ACTOR_PROXY,PROXY);
    fc_set_u32(PLAYER+PC_PLAYER_DISPLACEMENT_Z,99);
    uint32_t held=FC_FORM_TOGGLE|FC_INPUT_FORWARD|FC_PLAYER_GUN|FC_INPUT_CAMERA;
    fc_set_u32(PLAYER+PC_PLAYER_ACTIONS,held);
    fc_set_u8(PLAYER+PC_PLAYER_FORM_BLOCKED,1);
    FcPlayerMotion m=fc_move_player(ACTOR,1,1);
    assert(!form && !m.started_change && feedback==1 && !clips && movement==held);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Z)==99 && !fc_get_u32(PLAYER+PC_PLAYER_DISPLACEMENT_Z));
    fc_set_u8(PLAYER+PC_PLAYER_FORM_BLOCKED,0);
    m=fc_move_player(ACTOR,1,1);
    assert(m.started_change && m.landing_damage==27 && form && clips==2);
    assert(movement==FC_INPUT_CAMERA && fc_get_u32(PLAYER+PC_PLAYER_ACTIONS)==(FC_PLAYER_GUN|FC_INPUT_CAMERA));
    fc_set_u32(PLAYER+PC_PLAYER_FORM_BLEND,65536-160);
    assert(!fc_move_player(ACTOR,1,1).started_change);
    assert(fc_get_u8(PLAYER+PC_PLAYER_FORM_DIRECTION)==1 && advances==4 && clips==2);
    assert(!fc_move_player(ACTOR,1,1).started_change);
    assert(!fc_get_u8(PLAYER+PC_PLAYER_FORM_DIRECTION) && refreshes==3 && bounds==6 && clips==4);

    /* A pending reverse request still runs when local input is suppressed. */
    fc_set_u8(PLAYER+PC_PLAYER_SUPPRESS_INPUT,1);
    fc_set_u8(PLAYER+PC_PLAYER_REQUESTED_FORM,0);
    fc_set_u32(PLAYER+PC_PLAYER_FORM_BLEND,160);
    m=fc_move_player(ACTOR,1,1);
    assert(m.started_change && !movement && form && advances==6 && !ended);
    m=fc_move_player(ACTOR,1,1);
    assert(!form && !m.started_change && m.landing_damage==42 && ended==1);
    assert(clips==8 && advances==6 && bounds==10 && refreshes==5);

    fc_set_u8(PLAYER+PC_PLAYER_SUPPRESS_INPUT,0);
    fc_set_u32(0x511c08,FOCUS);
    fc_set_u32(PLAYER+PC_PLAYER_ACTIONS,held|FC_INPUT_MAP);
    m=fc_move_player(ACTOR,1,1);
    assert(!m.started_change && dismissed==1 && !fc_get_u32(PC_ACTIVATION_CENTER));
    assert(movement==FC_FORM_LIMITED && fc_get_u32(PLAYER+PC_PLAYER_MAP_STATE)==3);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Z)==99);
    fc_game_storage_end();
    return 0;
}
