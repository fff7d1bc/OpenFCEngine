/* A change of form synchronizes two animation instances. Drive the real
   walk and hover entries with zero substeps to isolate the animation clock. */
#include "record_setup.h"
#include "player_movement.h"
#include "gameplay/player/player_form.h"
#include "gameplay/player/native_form.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "wreckage_queries.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "input/native_action.h"
#include "rendering/models/animation.h"
#include "audio/game_audio.h"
#include <assert.h>

enum {
    ACTOR=TEST_RECORD(0x5000), PLAYER=TEST_RECORD(0x6000), PROXY=TEST_RECORD(0x7000),
    FOCUS=TEST_RECORD(0x8000), MODEL=TEST_RECORD(0x9000), BOX=TEST_RECORD(0xa000),
    COLLIDER=TEST_RECORD(0xb000), PROGRAM=17
};
static unsigned clips,advances,bounds,refreshes,feedback,ended,dismissed;
static uint32_t movement;
static bool hovering;

static void observe_movement(uint32_t actor,uint32_t elapsed,uint32_t steps,uint32_t actions,bool hover) {
    assert(actor==ACTOR && elapsed==1 && !steps && bounds==2*refreshes);
    movement=actions;
    hovering=hover;
}
static void observe_shape(uint32_t actor,uint32_t blend) {
    assert(actor==ACTOR && blend<=65536 && blend==fc_get_u32(PLAYER+PC_PLAYER_FORM_BLEND));
    ++refreshes;
}

uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    static const unsigned expected[]={2,12,1,13,2,12,0,0};
    assert(clips<8 && index==expected[clips]);
    assert(state==((clips&1)?ACTOR+PC_MOTION_ANIMATION:PROXY+PC_PROXY_ANIMATION));
    assert(!flags && request==((clips==4 || clips==5)?UINT32_MAX:1));
    /* Only the hover idle clip sees the marker and timer before reset. */
    if (clips==3 || clips==7) {
        assert(fc_get_u16(ACTOR+PC_ACTOR_FORM_MARKER)==(clips==3?71:0));
        assert(fc_get_u16(PLAYER+PC_PLAYER_HOVER_IDLE)==(clips==3?32:0));
    }
    ++clips;
    return 0;
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    int body=advances++&1;
    assert(actor==ACTOR && !selector && elapsed==fc_get_u32(PLAYER+PC_PLAYER_FORM_BLEND));
    assert(state==(body?ACTOR+PC_MOTION_ANIMATION:PROXY+PC_PROXY_ANIMATION));
    return 0;
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    if (bounds==2*refreshes) {
        /* Walking also publishes its own body frame after movement. */
        assert(!hovering && instance==ACTOR+PC_ACTOR_MODEL && frame==4);
        return;
    }
    int body=bounds++&1;
    assert(instance==(body?ACTOR:PROXY)+PC_ACTOR_MODEL);
    assert(frame==(body?4u:UINT32_MAX));
}
void fc_sound_event(uint32_t command,uint32_t actor) {
    assert(command==42 && actor==ACTOR);
    ++feedback;
}
void fc_follow_sound(uint32_t command,uint32_t actor) {
    assert(actor==ACTOR && (command==40 || command==255));
    ended+=command==255;
}

/* The real retirement delivers this script before Map becomes held.
   Its button change must affect retained input only. */
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    assert(program==PROGRAM && event==1 && initial==UINT32_MAX && owner==FOCUS);
    assert(fc_get_u32(PC_ACTIVATION_CENTER)==FOCUS && !fc_get_u32(PLAYER+PC_PLAYER_MAP_STATE));
    fc_set_u32(PC_ACTIVATION_CENTER,PROXY);
    fc_set_u32(PLAYER+PC_PLAYER_MAP_STATE,2);
    fc_set_u32(PLAYER+PC_PLAYER_ACTIONS,FC_PLAYER_GUN|FC_INPUT_MAP);
    ++dismissed;
    return 0;
}
void fc_stop_actor_sound(int channel) { (void)channel; assert(0); }
static void observe_script(uint32_t mode) { (void)mode; assert(0); }
void fc_sound_loop(uint32_t event,uint32_t actor) { (void)event; (void)actor; assert(0); }
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message; assert(0); return 0;
}
uint32_t fc_surface_player_hit(FcActorMessage message) {
    (void)message; assert(0); return 0;
}

int main(void) {
    fc_trace_wreckage(observe_script,NULL);
    assert(fc_test_world_begin());
    fc_trace_motion(observe_movement,observe_shape);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u32(ACTOR+PC_ACTOR_PROXY,PROXY);
    fc_set_u32(ACTOR+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOX);
    fc_set_u32(PLAYER+PC_PLAYER_BOX,COLLIDER);
    fc_set_u16(ACTOR+PC_MOTION_FRAME,4);
    fc_set_u16(PROXY+PC_PROXY_FRAME,UINT16_MAX);
    fc_set_u32(PLAYER+PC_PLAYER_DISPLACEMENT_Z,99);
    uint32_t held=FC_INPUT_CHANGE_TARGET|FC_PLAYER_USE|FC_INPUT_FORWARD|FC_PLAYER_GUN|FC_INPUT_CAMERA;
    fc_set_u32(PLAYER+PC_PLAYER_ACTIONS,held);
    fc_set_u8(PLAYER+PC_PLAYER_FORM_BLOCKED,1);
    FcPlayerMotion m=fc_move_player(ACTOR,1,0);
    assert(!hovering && !m.started_change && feedback==1 && !clips && movement==held);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Z)==99 && !fc_get_u32(PLAYER+PC_PLAYER_DISPLACEMENT_Z));
    fc_set_u8(PLAYER+PC_PLAYER_FORM_BLOCKED,0);
    m=fc_move_player(ACTOR,1,0);
    assert(m.started_change && !m.landing_damage && hovering && clips==2);
    assert(movement==FC_INPUT_CAMERA && fc_get_u32(PLAYER+PC_PLAYER_ACTIONS)==(FC_PLAYER_GUN|FC_INPUT_CAMERA));
    fc_set_u32(PLAYER+PC_PLAYER_FORM_BLEND,65536-160);
    assert(!fc_move_player(ACTOR,1,0).started_change);
    assert(fc_get_u8(PLAYER+PC_PLAYER_FORM_DIRECTION)==1 && advances==4 && clips==2);
    fc_set_u16(ACTOR+PC_ACTOR_FORM_MARKER,71);
    fc_set_u16(PLAYER+PC_PLAYER_HOVER_IDLE,32);
    assert(!fc_move_player(ACTOR,1,0).started_change);
    assert(!fc_get_u8(PLAYER+PC_PLAYER_FORM_DIRECTION) && refreshes==3 && bounds==6 && clips==4);
    assert(fc_get_u16(PLAYER+PC_PLAYER_COLLIDER+PC_SHAPE_HEIGHT)==115 && fc_get_u32(ACTOR+PC_ACTOR_Y)==4096);

    /* A pending reverse request still runs when local input is suppressed. */
    fc_set_u8(PLAYER+PC_PLAYER_SUPPRESS_INPUT,1);
    fc_set_u8(PLAYER+PC_PLAYER_REQUESTED_FORM,0);
    fc_set_u32(PLAYER+PC_PLAYER_FORM_BLEND,160);
    m=fc_move_player(ACTOR,1,0);
    assert(m.started_change && !movement && hovering && advances==6 && !ended);
    fc_set_u16(ACTOR+PC_ACTOR_FORM_MARKER,71);
    fc_set_u16(PLAYER+PC_PLAYER_HOVER_IDLE,32);
    m=fc_move_player(ACTOR,1,0);
    assert(!hovering && !m.started_change && !m.landing_damage && ended==1);
    assert(clips==8 && advances==6 && bounds==10 && refreshes==5);
    assert(fc_get_u16(PLAYER+PC_PLAYER_COLLIDER+PC_SHAPE_HEIGHT)==294 && !fc_get_u32(ACTOR+PC_ACTOR_Y));

    fc_set_u8(PLAYER+PC_PLAYER_SUPPRESS_INPUT,0);
    fc_set_u32(FOCUS+PC_ACTOR_ID,591);
    fc_set_u32(FOCUS+PC_ACTOR_RETIRE_SCRIPT,PROGRAM);
    fc_set_u32(PC_ACTIVATION_CENTER,FOCUS);
    fc_set_u32(PLAYER+PC_PLAYER_ACTIONS,held|FC_INPUT_MAP);
    m=fc_move_player(ACTOR,1,0);
    assert(!m.started_change && dismissed==1 && !fc_get_u32(PC_ACTIVATION_CENTER));
    assert(!fc_get_u32(FOCUS+PC_ACTOR_ID) && fc_get_u32(PLAYER+PC_PLAYER_MAP_STATE)==3);
    assert(movement==(FC_INPUT_MAP|FC_INPUT_CAMERA) && fc_get_u32(PLAYER+PC_PLAYER_ACTIONS)==FC_INPUT_MAP);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Z)==99);
    fc_game_storage_end();
    return 0;
}
