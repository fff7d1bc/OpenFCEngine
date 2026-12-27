/* Run the real player update with a small supporting cast. In particular,
   a change of mission phase during targeting must be visible to firing. */
#include <assert.h>
#include <string.h>
#include "platform/records.h"
#include "gameplay/player/player_update.h"
#include "gameplay/player/player_form.h"
#include "gameplay/player/player_mounts.h"
#include "gameplay/player/player_setup.h"
#include "gameplay/player/vitals.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/player/native_recovery.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/combat/damage.h"
#include "gameplay/combat/targeting.h"
#include "gameplay/mission_view.h"
#include "gameplay/physics/floor.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/player_fire.h"
#include "gameplay/weapons/projectile_launch.h"
#include "rendering/view/camera.h"
#include "rendering/effects/effect_request.h"
#include "input/native_action.h"
#include "input/rewrite_input_layout.h"
#include "audio/game_audio.h"

enum { SIZE=8192 };
static uint32_t actor,player,proxy,session,opponent,brain;

static unsigned shots,cameras,respawns,meters,exits;
static int leave,transform;
static uint32_t dt=9;
enum Step { IDLE, METER, ACTIONS, MOVED, CHANGING, CUE, LANDED, ACQUIRED, BOUNDS, MOUNTS, TARGET, FIRED, CAMERA };
static enum Step step;

void fc_update_meter(uint32_t id,unsigned slot,uint32_t amount) {
    assert(id==player && !slot && amount==(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH));
    ++meters;
    step=METER;
}
uint32_t fc_actor_actions(uint32_t input) {
    assert(step==METER && input==123);
    step=ACTIONS;
    return 17;
}
FcPlayerMotion fc_move_player(uint32_t id,uint32_t elapsed,uint32_t steps) {
    assert(step==ACTIONS && id==actor && elapsed==dt && steps==1);
    assert(fc_get_u32(player+PC_PLAYER_ACTIONS)==17);
    step=MOVED;
    return (FcPlayerMotion){transform?8u:0u,transform};
}
uint32_t fc_request_effect(uint32_t id,uint32_t code,const void *overrides,uint32_t bank,uint32_t handler) {
    assert(step==MOVED && id==actor && code==4 && bank==1 && !handler);
    const uint32_t *record=overrides;
    assert(record[17]==proxy+PC_ACTOR_MODEL && record[18]==0x4000);
    step=CHANGING;
    return 0;
}
void fc_sound_event(uint32_t cue,uint32_t id) {
    assert(step==CHANGING && id==actor && cue==21);
    step=CUE;
}
void fc_player_contact(FcActorMessage message) {
    assert(step==CUE && message.actor==actor && message.method==FC_HIT_IMPACT);
    assert(message.impact->source==actor && message.impact->kind==1 && message.impact->amount==8);
    step=LANDED;
}
void fc_acquire_target(uint32_t id,uint8_t automatic) {
    assert(step==(transform?LANDED:MOVED) && id==actor && automatic);
    step=ACQUIRED;
}
void fc_refresh_model_center(uint32_t instance) {
    assert(step==ACQUIRED && instance==actor+PC_ACTOR_MODEL);
    step=BOUNDS;
}
void fc_update_player_mounts(uint32_t id,uint32_t elapsed) {
    assert(step==BOUNDS && id==proxy && elapsed==dt);
    step=MOUNTS;
}
void fc_tick_target(uint32_t id,uint32_t delta) {
    assert(step==MOUNTS && id==actor && delta==dt);
    if (leave) fc_set_u32(PC_PHASE,FC_PHASE_LEAVE);
    step=TARGET;
}
void fc_fire_player_weapons(uint32_t id) {
    assert(step==TARGET && id==actor && !leave);
    ++shots;
    step=FIRED;
}
void fc_update_camera(uint32_t id,uint32_t elapsed,uint32_t steps) {
    assert(step==(leave?TARGET:FIRED) && id==actor && elapsed==dt);
    assert(steps==(cameras?5u:4u));
    ++cameras;
    step=CAMERA;
}
uint32_t fc_end_actor(uint32_t id,uint8_t retire,uint8_t emit) {
    assert(id==actor && !retire && !emit);
    assert(!fc_get_u8(player+PC_PLAYER_LOSS_MARKER));
    return 1;
}
void fc_trigger_exit(uint32_t id) { assert(id==actor); ++exits; }
void fc_respawn_player(uint32_t id) {
    assert(id==actor && !(fc_get_u32(proxy+PC_ACTOR_FLAGS)&FC_RECOVERY_WAIT));
    assert(!(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_RECOVERY_WAIT));
    ++respawns;
}
uint32_t fc_find_actor_by_id(uint32_t id) { assert(id==42); return opponent; }
void fc_player_requests(uint32_t id) { (void)id; assert(0); }
void fc_refresh_injury(uint32_t id,int32_t previous) { (void)id; (void)previous; assert(0); }
void fc_player_hit(uint32_t id,uint32_t amount,uint32_t ref) { (void)id; (void)amount; (void)ref; assert(0); }
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *surface,volatile uint32_t *support) {
    (void)point; (void)normal; (void)surface; (void)support; assert(0);
    return 0;
}
uint32_t fc_launch_debris(uint32_t model,const volatile uint32_t point[3],uint32_t id) {
    (void)model; (void)point; (void)id; assert(0);
    return 0;
}

int main(void) {
    assert(fc_game_storage_begin());
    actor=fc_game_allocate(SIZE);
    assert(actor);
    memset(fc_game_pointer(actor),0,SIZE);
    player=actor+1024; proxy=actor+2048; session=actor+3072;
    opponent=actor+4096; brain=actor+5120;
    fc_set_u32(PC_SESSION,session);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u32(pc_input_word(0),123);
    fc_set_u32(actor+PC_ACTOR_PLAYER,player);
    fc_set_u32(actor+PC_ACTOR_PROXY,proxy);
    transform=1;
    fc_tick_player(actor,dt);
    assert(step==CAMERA && shots==1);
    leave=1;
    transform=0;
    fc_tick_player(actor,dt);
    assert(step==CAMERA && cameras==2 && shots==1 && meters==2);

    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u32(session+PC_SESSION_MODE,FC_SESSION_ASSAULT);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u32(PC_CAPTAIN_ACTOR,opponent);
    fc_set_u32(opponent+PC_ACTOR_CAPTAIN_STATE,brain);
    fc_set_u16(opponent+PC_ACTOR_NUMBER,9);
    fc_set_u32(actor+PC_ACTOR_KILLER,42);
    fc_set_u16(actor+PC_ACTOR_MAX_HEALTH,50);
    fc_set_u8(player+PC_PLAYER_LOSS_MARKER,1);
    fc_player_death(actor);
    assert(fc_get_u16(player+PC_PLAYER_RESPAWN)==FC_RECOVERY_BRIEF && !exits);
    assert(fc_get_u16(actor+PC_ACTOR_HEALTH)==50 && fc_get_u16(proxy+PC_ACTOR_HEALTH)==50);
    assert(fc_get_u16(brain+60)==1 && fc_get_u16(player+22)==1);
    /* Recovery still spends effect time and clears the muzzle. Both
       protection clocks and the held action word wait for active play. */
    fc_set_u16(player+794,FC_RECOVERY_BRIEF+1);
    fc_set_u16(player+804,80);
    fc_set_u16(player+806,90);
    fc_set_u8(player+764,1);
    fc_tick_player(actor,FC_RECOVERY_BRIEF-1);
    assert(!respawns && fc_get_u16(player+794)==2 && fc_get_u8(player+764)==255);
    assert(fc_get_u32(player+48)==17 && fc_get_u16(player+804)==80 && fc_get_u16(player+806)==90);
    fc_tick_player(actor,1);
    assert(respawns==1 && shots==1 && cameras==2 && meters==4);
    assert(fc_get_u16(player+794)==1 && fc_get_u16(player+804)==80 && fc_get_u16(player+806)==90);

    fc_set_u32(session+PC_SESSION_MODE,0);
    fc_set_u8(player+PC_PLAYER_LOSS_MARKER,1);
    fc_player_death(actor);
    assert(exits==1 && meters==5);
    assert(fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_LOST_PLAYER);
    assert(fc_get_u32(proxy+PC_ACTOR_METHOD)==FC_ACTOR_LOST_PROXY);
    fc_game_release(actor);
    fc_game_storage_end();
    return 0;
}
