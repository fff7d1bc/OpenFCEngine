/* Run a sequence on a flat floor. Character movement owns its state
   across steps, including steps with no directional input. */
#include "gameplay/player/player_motion.h"
#include "gameplay/player/native_locomotion.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "gameplay/physics/player_contact.h"
#include "gameplay/physics/player_surface.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/physics/terrain_ray.h"
#include "gameplay/combat/damage.h"
#include "gameplay/actors/actor_callbacks.h"
#include "input/native_action.h"
#include "resources/native_lifetime.h"
#include "math/normal_table.h"
#include "math/native_math.h"
#include "math/native_vector.h"
#include "rendering/models/animation.h"
#include "audio/game_audio.h"
#include "platform/records.h"
#include <assert.h>

enum { HEIGHT=42000 };
static uint32_t actor,player;
static unsigned queries,sweeps,landings,sounds,last_sound;
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    (void)point;
    if (normal) {
        normal[0]=normal[2]=0;
        normal[1]=65536;
    }
    if (material) *material=0;
    if (support) *support=0;
    ++queries;
    return HEIGHT;
}

void fc_turn_from_contact(uint32_t body) {
    assert(body==actor);
    fc_set_u16(actor+PC_ACTOR_HEADING,128);
}
uint32_t fc_landing_damage(uint32_t body,uint32_t speed) {
    assert(body==actor && speed>0x50000);
    ++landings;
    return 17;
}
void fc_sweep_player(uint32_t body,uint32_t count) {
    assert(body==actor && !count);
    ++sweeps;
}
void fc_follow_sound(uint32_t command,uint32_t body) {
    assert(body==actor);
    last_sound=command;
    ++sounds;
}
void fc_step_on_surface(uint32_t body,uint32_t material) {
    (void)body; (void)material;
    assert(0);
}
uint32_t fc_model_overlap(uint32_t a,uint32_t b) {
    (void)a; (void)b;
    assert(0); return 0;
}
void fc_queue_contact(uint32_t body,uint32_t other,uint32_t hits,uint32_t flags) {
    (void)body; (void)other; (void)hits; (void)flags;
    assert(0);
}
void fc_player_hit(uint32_t body,uint32_t amount,uint32_t id) {
    (void)body; (void)amount; (void)id;
    assert(0);
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message;
    assert(0); return 0;
}
uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *top,uint32_t mode) {
    (void)start; (void)end; (void)hit; (void)top; (void)mode;
    assert(0); return 0;
}

static void reset(void) {
    actor=fc_game_allocate(1024);
    player=fc_game_allocate(1024);
    fc_set_u32(actor+PC_ACTOR_PLAYER,player);
    fc_set_u32(actor+PC_ACTOR_PROXY,fc_game_allocate(512));
    fc_set_u32(actor+PC_MOTION_DESCRIPTOR,fc_game_allocate(512));
    fc_set_u32(actor+PC_ACTOR_X,110000);
    fc_set_u32(actor+PC_ACTOR_Y,HEIGHT);
    fc_set_u32(actor+PC_ACTOR_Z,240000);
    fc_set_u32(player+PC_PLAYER_BOX,fc_game_allocate(512));
    fc_set_u32(player+PC_PLAYER_NORMAL_Y,65536);
    fc_set_u8(player+PC_PLAYER_FORM,1);
    sounds=queries=sweeps=landings=0;
}

static void check_hover(void) {
    reset();
    fc_set_u16(player+PC_PLAYER_HOVER_IDLE,2047);
    assert(!fc_hover_player(actor,4,0,0));
    assert(sounds==1 && last_sound==40 && !queries && !sweeps);
    assert(fc_get_u16(player+PC_PLAYER_HOVER_IDLE)==2048);
    assert(!fc_hover_player(actor,8,3,FC_INPUT_TURN_RIGHT|FC_INPUT_FORWARD));
    assert(sounds==2 && last_sound==41 && queries==3 && sweeps==3);
    assert(!fc_get_u16(player+PC_PLAYER_HOVER_IDLE));
    assert(fc_get_u16(player+PC_PLAYER_HOVER_TURN)==24);
    assert(fc_get_u16(actor+PC_ACTOR_HEADING)==24);
    assert(!fc_hover_player(actor,8,1,FC_INPUT_TURN_LEFT));
    assert((int16_t)fc_get_u16(player+PC_PLAYER_HOVER_TURN)==-8);
    assert(fc_get_u16(actor+PC_ACTOR_HEADING)==20);
    assert(!fc_hover_player(actor,8,1,0));
    assert(!fc_get_u16(player+PC_PLAYER_HOVER_TURN));
    fc_set_u8(actor+PC_MOTION_TURN_QUEUED,16);
    assert(!fc_hover_player(actor,8,1,FC_INPUT_TURN_RIGHT));
    assert(!fc_get_u8(actor+PC_MOTION_TURN_QUEUED));
    assert(fc_get_u16(actor+PC_ACTOR_HEADING)==128);

    reset();
    fc_set_u8(actor+PC_MOTION_FLAGS,FC_WALK_AIRBORNE);
    fc_set_u32(player+PC_PLAYER_VELOCITY_Y,0u-0x60000);
    assert(fc_hover_player(actor,8,2,0)==17);
    assert(landings==1 && sweeps==2 && queries==2);
    assert(fc_get_u32(actor+PC_ACTOR_Y)==HEIGHT);
    assert(!(fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE));
}

static unsigned clips,advances,bounds,event_count;
static uint32_t events[8],result;
void fc_sound_loop(uint32_t command,uint32_t body) {
    assert(body==actor && event_count<8);
    events[event_count++]=command;
}
uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    assert(state==actor+PC_MOTION_ANIMATION && request==1 && flags==1);
    fc_set_u8(actor+PC_MOTION_CLIP_INDEX,index);
    ++clips;
    return index;
}
uint32_t fc_clip_step(uint32_t body,uint32_t state,uint32_t rate,uint32_t transition) {
    assert(body==actor && state==actor+PC_MOTION_ANIMATION);
    assert(rate<0x10000 && transition<=2);
    ++advances;
    return result;
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    assert(instance==actor+PC_ACTOR_MODEL && !frame);
    ++bounds;
}

static void check_walk(void) {
    reset();
    fc_set_u8(player+PC_PLAYER_FORM,0);
    assert(!fc_walk_player(actor,0,FC_INPUT_FORWARD));
    assert(!clips && !queries && !sweeps && !advances && bounds==1);
    result=(24u<<13)|(9u<<1);
    assert(!fc_walk_player(actor,1,FC_INPUT_FORWARD));
    assert(clips==1 && advances==1 && bounds==2);
    assert(event_count==3 && events[0]==9 && events[1]==0 && events[2]==24);
    assert(fc_get_u8(actor+PC_MOTION_MODE)==FC_WALK_FORWARD);
    assert(fc_get_u8(actor+PC_MOTION_CLIP)==8);
    result=0;
    assert(!fc_walk_player(actor,1,FC_INPUT_FORWARD|FC_PLAYER_JUMP));
    assert(fc_get_u8(actor+PC_MOTION_MODE)==FC_WALK_RUN_LAUNCH);
    assert(clips==2 && queries==2 && advances==2 && bounds==3 && sweeps==2);

    reset();
    fc_set_u8(player+PC_PLAYER_FORM,0);
    fc_set_u8(actor+PC_MOTION_FLAGS,FC_WALK_AIRBORNE);
    fc_set_u32(player+PC_PLAYER_VELOCITY_Y,0u-0x60000);
    assert(fc_walk_player(actor,1,0)==17);
    assert(landings==1 && sweeps==1 && queries==1);
    assert(fc_get_u32(actor+PC_ACTOR_Y)==HEIGHT);
    assert(fc_get_u8(actor+PC_MOTION_MODE)==FC_WALK_HARD_LANDING);
    assert(fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_LANDED);
}
int main(void) {
    assert(fc_game_storage_begin());
    fc_set_u32(0x4a3aec,500000);
    fc_set_u32(0x4a3af4,500000);
    uint32_t table=fc_game_allocate(FC_ROOT_COUNT*2);
    fc_set_u32(PC_NORM_TABLE,table);
    for (unsigned i=0;i<FC_ROOT_COUNT;i++) {
        uint32_t root=fc_root_q16(fc_reciprocal(i));
        fc_set_u16(table+2*i,fc_norm_table_entry(root,(int)fc_bit_index(root)-10));
    }
    for (unsigned i=0;i<1025;i++) fc_set_u16(0x48b8c8+2*i,i*16);
    check_hover();
    check_walk();
    fc_game_storage_end();
    return 0;
}
