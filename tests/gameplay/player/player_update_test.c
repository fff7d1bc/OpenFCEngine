/* Run the real player update with a small supporting cast. In particular,
   a change of mission phase during targeting must be visible to firing. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "platform/records.h"
#include "gameplay/player/rust_player.h"
#include "gameplay/player/player_form.h"
#include "gameplay/player/player_mounts.h"
#include "player_fixture.h"
#include "gameplay/player/vitals.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/combat/damage.h"
#include "gameplay/combat/targeting.h"
#include "gameplay/mission_view.h"
#include "gameplay/physics/floor.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/player_fire.h"
#include "projectile_construction_traps.h"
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
enum Step { IDLE, METER, MOVED, CHANGING, CUE, LANDED, ACQUIRED, BOUNDS, MOUNTS, TARGET, FIRED, CAMERA };
static enum Step step;

void fc_update_meter(uint32_t id,unsigned slot,uint32_t amount) {
    assert(id==player && !slot && amount==(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH));
    ++meters;
    step=METER;
}
FcPlayerMotion fc_move_player(uint32_t id,uint32_t elapsed,uint32_t steps) {
    assert(step==METER && id==actor && elapsed==dt && steps==1);
    assert(fc_get_u32(player+PC_PLAYER_ACTIONS)==FC_PLAYER_GUN);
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
static void check_center(uint32_t instance) {
    assert(step==ACQUIRED && instance==actor+PC_ACTOR_MODEL);
    step=BOUNDS;
}
static void check_mounts(uint32_t id,uint32_t elapsed) {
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
static void check_camera(uint32_t id,uint32_t elapsed,uint32_t steps) {
    assert(step==(leave?TARGET:FIRED) && id==actor && elapsed==dt);
    assert(steps==(cameras?5u:4u));
    if (!cameras) {
        assert(fc_get_u16(player+PC_PLAYER_EFFECT_TIME)==1);
        assert(fc_get_u16(player+PC_PLAYER_BLINK)==dt+4);
        fc_set_u16(player+PC_PLAYER_BLINK,dt+3);
        fc_set_u16(player+PC_PLAYER_PROTECTION,dt+2);
    }
    ++cameras;
    step=CAMERA;
}
uint32_t fc_end_actor(uint32_t id,uint8_t retire,uint8_t emit) {
    assert(id==actor && !retire && !emit);
    assert(!fc_get_u8(player+PC_PLAYER_LOSS_MARKER));
    return 1;
}
void fc_trigger_exit(uint32_t id) { assert(id==actor); ++exits; }
/* The turn example starts with an existing pair. The real roster owns
   publication and the saved return point even in this isolated check. */
_Noreturn void fc_player_fatal(const char *format,...) { (void)format; abort(); }
static void bind_pair(void) {
    fc_set_u32(actor+PC_ACTOR_PROXY,proxy);
    fc_set_u32(proxy+PC_PROXY_OWNER,actor);
    fc_set_u8(proxy+PC_ACTOR_CLASS,FC_CLASS_PLAYER_PROXY);
    fc_test_bind_player(actor,player,(FcTestSpawn){{1,2,3},-4});
}
static void check_return(uint32_t id,FcTestSpawn spawn) {
    assert(id==actor && spawn.position[2]==3 && spawn.heading==-4);
    assert(!(fc_get_u32(proxy+PC_ACTOR_FLAGS)&FC_RECOVERY_WAIT));
    assert(!(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_RECOVERY_WAIT));
    assert(fc_get_u32(actor+PC_ACTOR_ID)==1 && fc_get_u32(proxy+PC_ACTOR_ID)==2);
    ++respawns;
}
void fc_refresh_injury(uint32_t id,int32_t previous) { (void)id; (void)previous; assert(0); }
void fc_player_hit(uint32_t id,uint32_t amount,uint32_t ref) { (void)id; (void)amount; (void)ref; assert(0); }
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *surface,volatile uint32_t *support) {
    (void)point; (void)normal; (void)surface; (void)support; assert(0);
    return 0;
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message; abort();
}
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    (void)bytes; (void)kind; abort();
}

int32_t fc_rs_player_loss(uint32_t actor,uint32_t block,uint64_t generation,uint8_t effects);
int32_t fc_rs_player_turn(uint32_t actor,uint32_t block,uint64_t generation,uint32_t elapsed);
int32_t fc_rs_player_finish_turn(uint32_t actor,uint32_t block,uint64_t generation,uint32_t elapsed);

/* Give this update its own neighbors. Changes made in callbacks must be
   visible to the next step, even if they end the current mission. */
typedef struct {
    FcPlayerMotion (*drive)(uint32_t,uint32_t,uint32_t);
    void (*land)(uint32_t,uint32_t,uint16_t);
    void (*acquire)(uint32_t,uint8_t);
    void (*center)(uint32_t);
    void (*mounts)(uint32_t,uint32_t);
    void (*retain)(uint32_t,uint32_t);
    void (*fire)(uint32_t);
    void (*camera)(uint32_t,uint32_t,uint32_t);
    void (*relocate)(uint32_t,FcTestSpawn);
} Order;
void fc_test_tick_player(uint32_t,uint32_t,Order);

static void landed(uint32_t body,uint32_t number,uint16_t amount) {
    FcActorImpact impact={.id=number,.source=body,.amount=amount,.kind=1};
    fc_player_contact(fc_impact_message(body,&impact,0));
}

static void tick(uint32_t body,uint32_t elapsed) {
    fc_test_tick_player(body,elapsed,(Order){fc_move_player,landed,fc_acquire_target,
                                             check_center,check_mounts,
                                             fc_tick_target,fc_fire_player_weapons,
                                             check_camera,check_return});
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
    fc_set_u32(pc_input_word(0),FC_BUTTON_GUN|123);
    fc_set_u32(actor+PC_ACTOR_PLAYER,player);
    fc_set_u32(actor+PC_ACTOR_ID,1);
    fc_set_u32(proxy+PC_ACTOR_ID,2);
    fc_set_u32(PC_ACTOR_HEAD,opponent);
    fc_set_u32(opponent+PC_ACTOR_ID,42);
    fc_players_begin();
    bind_pair();
    uint64_t generation=fc_player_handle(actor);
    assert(generation);
    fc_set_u16(player+PC_PLAYER_EFFECT_TIME,dt+1);
    fc_set_u16(player+PC_PLAYER_BLINK,dt+4);
    transform=1;
    tick(actor,dt);
    assert(step==CAMERA && shots==1);
    assert(fc_get_u16(player+PC_PLAYER_BLINK)==3 && fc_get_u16(player+PC_PLAYER_PROTECTION)==2);
    leave=1;
    transform=0;
    tick(actor,dt);
    assert(step==CAMERA && cameras==2 && shots==1 && meters==2);

    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u32(session+PC_SESSION_MODE,FC_SESSION_ASSAULT);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u32(PC_CAPTAIN_ACTOR,opponent);
    fc_set_u32(opponent+PC_ACTOR_CAPTAIN_STATE,brain);
    fc_set_u16(opponent+PC_ACTOR_NUMBER,9);
    fc_set_u32(actor+PC_ACTOR_KILLER,0x4000002a);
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
    tick(actor,FC_RECOVERY_BRIEF-1);
    assert(!respawns && fc_get_u16(player+794)==2 && fc_get_u8(player+764)==255);
    assert(fc_get_u32(player+PC_PLAYER_ACTIONS)==FC_PLAYER_GUN && fc_get_u16(player+804)==80 && fc_get_u16(player+806)==90);
    tick(actor,3);
    assert(respawns==1 && shots==1 && cameras==2 && meters==4);
    /* The synthetic motion reset leaves both signed overshoots visible. */
    assert(fc_get_u16(player+PC_PLAYER_RESPAWN)==0xfffe);
    assert(fc_get_u16(player+794)==0xffff && fc_get_u16(player+804)==80 && fc_get_u16(player+806)==90);

    fc_set_u32(session+PC_SESSION_MODE,0);
    fc_set_u8(player+PC_PLAYER_LOSS_MARKER,1);
    fc_player_death(actor);
    assert(exits==1 && meters==5);
    assert(fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_LOST_PLAYER);
    assert(fc_get_u32(proxy+PC_ACTOR_METHOD)==FC_ACTOR_LOST_PROXY);
    assert(fc_rs_player_release(actor,player,generation)==1);
    fc_players_end();
    /* A delayed camera return must not age a new pilot at the same keys. */
    fc_players_begin();
    bind_pair();
    assert(fc_rs_player_finish_turn(actor,player,generation,dt)==0);
    assert(fc_get_u16(player+PC_PLAYER_BLINK)==80 && fc_get_u16(player+PC_PLAYER_PROTECTION)==90);
    /* A reused actor key with a different owner is no longer our proxy. */
    fc_set_u32(proxy+PC_PROXY_OWNER,opponent);
    fc_set_u32(proxy+PC_ACTOR_ID,77);
    assert(fc_rs_player_loss(actor,player,fc_player_handle(actor),0)==0);
    assert(fc_get_u32(proxy+PC_ACTOR_ID)==77 && exits==1);
    assert(fc_rs_player_release(actor,player,fc_player_handle(actor))==1);
    fc_players_end();
    fc_game_release(actor);
    fc_game_storage_end();
    /* Late Tick and Down must stop at the empty roster. The caller still
       owns the directory, but none of the pilot's pages remain mapped. */
    assert(!fc_game_pointer(actor));
    tick(actor,dt);
    fc_player_death(actor);
    assert(meters==5 && exits==1 && cameras==2 && shots==1);
    return 0;
}
