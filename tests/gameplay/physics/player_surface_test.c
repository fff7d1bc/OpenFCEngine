/* Floor tags can select different damage for each form and player.
   The impact handler may even replace the pilot while handling a hit. */
#include "record_setup.h"
#include "gameplay/physics/player_surface.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include <assert.h>

enum { ACTOR=TEST_RECORD(0x5000), PILOT=TEST_RECORD(0x6000), REPLACEMENT=TEST_RECORD(0x7000), SESSION=TEST_RECORD(0x8000) };
static unsigned hits;
static uint32_t cause;
static uint16_t damage;
uint32_t fc_player_mech_method(FcActorMessage message) {
    assert(message.actor==ACTOR && message.method==FC_HIT_IMPACT);
    assert(message.impact->kind==1 && !message.impact->source && !message.extra);
    ++hits;
    cause=message.impact->id;
    damage=message.impact->amount;
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,REPLACEMENT);
    return 0;
}
static void hazards(void) {
    fc_set_u8(PILOT+PC_PLAYER_SURFACE_FACTOR,3);
    fc_set_u8(REPLACEMENT+PC_PLAYER_SURFACE_FACTOR,2);
    fc_set_u8(0x48c290+8,17);
    fc_set_u8(0x48c290+9,21);
    fc_step_on_surface(ACTOR,14);
    assert(hits==1 && cause==14u-100 && damage==17);
    assert(fc_get_u8(PILOT+PC_PLAYER_SURFACE_FACTOR)==3);
    assert(!fc_get_u8(REPLACEMENT+PC_PLAYER_SURFACE_FACTOR));
    fc_step_on_surface(ACTOR,15);
    assert(hits==1);
    fc_set_u8(REPLACEMENT+PC_PLAYER_INDEX,1);
    fc_step_on_surface(ACTOR,14);
    assert(hits==1);
    fc_step_on_surface(ACTOR,15);
    assert(hits==2 && damage==21);
    fc_set_u8(REPLACEMENT+PC_PLAYER_FORM,1);
    fc_set_u8(0x48c290+10,255);
    fc_step_on_surface(ACTOR,6);
    assert(hits==3 && damage==10000);
    fc_set_u8(PC_PLAYER_OVERRIDE+1,1);
    fc_step_on_surface(ACTOR,2);
    fc_step_on_surface(ACTOR,6);
    assert(hits==3);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PILOT);
}
static void motion(void) {
    fc_step_on_surface(ACTOR,3);
    assert(fc_get_u8(PILOT+PC_PLAYER_SURFACE_FACTOR)==2);
    fc_set_u8(ACTOR+PC_MOTION_FLAGS,1);
    fc_step_on_surface(ACTOR,36);
    assert(!fc_get_u32(ACTOR+PC_ACTOR_X));
    assert(fc_get_u8(PILOT+PC_PLAYER_SURFACE_FACTOR)==2);
    fc_set_u8(ACTOR+PC_MOTION_FLAGS,0);
    fc_step_on_surface(ACTOR,36);
    assert(fc_get_u32(ACTOR+PC_ACTOR_X)==512);
    assert(!fc_get_u8(PILOT+PC_PLAYER_SURFACE_FACTOR));
    fc_set_u8(ACTOR+PC_MOTION_TURN_QUEUED,3);
    fc_turn_from_contact(ACTOR);
    assert(fc_get_u16(ACTOR+PC_ACTOR_HEADING)==UINT16_MAX);
    fc_set_u16(ACTOR+PC_ACTOR_HEADING,700);
    fc_turn_from_contact(ACTOR);
    assert(fc_get_u16(ACTOR+PC_ACTOR_HEADING)==708);
}
static void landing(void) {
    fc_set_u16(ACTOR+PC_ACTOR_MAX_HEALTH,400);
    assert(!fc_landing_damage(ACTOR,0x93333));
    assert(!fc_landing_damage(ACTOR,0xffff0000));
    uint32_t hard=fc_landing_damage(ACTOR,0x300000);
    assert(hard && hard==fc_landing_damage(ACTOR,0x400000));
    fc_set_u16(PILOT+PC_PLAYER_PROTECTION,200);
    fc_step_on_surface(ACTOR,1);
    assert(fc_get_u8(PILOT+PC_PLAYER_FORM_BLOCKED));
    assert(fc_get_u8(PILOT+PC_PLAYER_LOSS_MARKER));
    assert(!fc_get_u16(PILOT+PC_PLAYER_PROTECTION));
    fc_set_u32(SESSION+PC_SESSION_OPTION_ONE,3);
    assert(!fc_landing_damage(ACTOR,0x300000));
    fc_step_on_surface(ACTOR,1);
    assert(fc_get_u8(PILOT+PC_PLAYER_REQUESTED_FORM));
}
int main(void) {
    assert(fc_test_world_begin());
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PILOT);
    hazards();
    motion();
    landing();
    fc_game_storage_end();
    return 0;
}
