/* Exercise live actor messages, the launch-to-fall crossing, and the
   mine's separate trigger, floor, ray and countdown decisions. */
#include "record_setup.h"
#include <assert.h>
#include <stdlib.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/combat/damage.h"
#include "gameplay/missions/mission_rules.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/terrain_ray.h"
#include "gameplay/weapons/native_field.h"
#include "gameplay/weapons/projectile_launch.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/native_packed.h"

enum {
    ACTOR=TEST_RECORD(0), OWNER=TEST_RECORD(0x1000), CHILD=TEST_RECORD(0x2000), OTHER=TEST_RECORD(0x3000),
    MODEL=TEST_RECORD(0x4000), BOXES=TEST_RECORD(0x5000), ROOTS=TEST_RECORD(0x10000)
};
static struct {
    uint32_t mask,ray,floor,grow,update;
    uint32_t allocated,effects,ids[4],codes[4],traces,triggers,rays,floors;
    uint32_t start[3],end[3],model_points,retired;
} seen;

void fc_retire_actor(uint32_t actor) {
    assert(actor==ACTOR);
    seen.retired++;
}
void fc_model_point(const void *pose,const void *point,void *out) {
    assert(pose==fc_game_pointer(ACTOR+PC_ACTOR_BASIS));
    assert(point==fc_game_pointer(BOXES+8-16));
    assert(out==fc_game_pointer(ACTOR+PC_ACTOR_BOUND_CENTER));
    seen.model_points++;
}
void fc_initialize_split(uint32_t actor,const struct FcActorRequest *request) {
    (void)actor; (void)request; abort();
}
void fc_initialize_mine(uint32_t actor,const struct FcActorRequest *request) {
    (void)actor; (void)request; abort();
}
void fc_split_explosion(uint32_t actor,uint32_t extra) { (void)actor; (void)extra; abort(); }
void fc_area_damage(const volatile uint32_t point[3],uint32_t amount,uint32_t radius,uint32_t owner) {
    (void)point; (void)amount; (void)radius; (void)owner; abort();
}
uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }

uint32_t fc_allocate_actor(uint32_t bytes) {
    assert(bytes==PC_SPLIT_BYTES && seen.allocated<4);
    unsigned lane=seen.allocated++;
    if (!(seen.mask&(1u<<lane))) return 0;
    uint32_t child=CHILD+256*lane;
    fc_set_u32(child+PC_ACTOR_ID,100+lane);
    fc_set_u32(child+PC_ACTOR_NEXT,200+lane);
    return child;
}
uint32_t fc_request_effect(uint32_t owner,uint32_t code,const void *overrides,
                           uint32_t bank,uint32_t handler) {
    assert(bank==1 && !handler && !overrides && seen.effects<4);
    seen.ids[seen.effects]=owner;
    seen.codes[seen.effects++]=(uint8_t)code;
    if (seen.update) fc_set_u8(ACTOR+PC_SPLIT_EFFECT,code+1);
    return 0;
}
void fc_start_actor_effect(uint32_t actor) {
    assert(actor==ACTOR && !fc_get_u16(actor+PC_MINE_RADIUS));
    if (seen.grow && !seen.triggers) fc_set_u32(PC_ACTIVE_COUNT,2);
    seen.triggers++;
}
void fc_wreckage_shell_trace(void) { seen.traces++; }
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(point==fc_game_pointer(ACTOR+PC_ACTOR_X) && !normal && !material && !support);
    seen.floors++;
    return seen.floor;
}
uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
    assert(!height && ((mode==1 && !hit) || (!mode && hit)));
    memcpy(seen.start,start,sizeof seen.start);
    memcpy(seen.end,end,sizeof seen.end);
    if (hit && seen.ray) memcpy(hit,(uint32_t[]){37,41,43},sizeof seen.start);
    seen.rays++;
    return seen.ray;
}

static void setup(void) {
    memset(&seen,0,sizeof seen);
    memset(fc_game_pointer(ACTOR),0,0x5000);
    fc_set_u32(PC_ACTIVE_COUNT,0);
    fc_set_u32(PC_NORM_TABLE,ROOTS);
    fc_set_u32(ACTOR+PC_ACTOR_MODEL,MODEL);
    fc_set_u16(ACTOR+PC_ACTOR_MODEL+PC_SHAPE_FRAME,UINT16_MAX);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u32(ACTOR+PC_ACTOR_ID,79);
    fc_set_u16(ACTOR+PC_ACTOR_HEALTH,20);
    fc_set_u32(ACTOR+PC_ACTOR_Y,0x10000);
    fc_set_u32(ACTOR+PC_FIELD_VX,0x8000);
    fc_set_u32(ACTOR+PC_FIELD_VY,0);
    fc_set_u32(ACTOR+PC_FIELD_VZ,0x4000);
    fc_set_u32(OWNER+PC_ACTOR_ID,42);
    fc_set_u8(OWNER+PC_ACTOR_TEAM,1);
    fc_random_seed(1234);
}

static void tick(int mine,uint32_t elapsed) {
    FcActorMessage message=fc_actor_message(FC_ACTOR_TICK_METHOD,ACTOR,elapsed,0);
    if (mine) fc_mine_method(message);
    else fc_split_effect_method(message);
    assert(seen.model_points==1);
}

static void shells(void) {
    setup();
    fc_set_u8(ACTOR+PC_SPLIT_SUBTYPE,FC_SPLIT_PARENT);
    fc_set_u32(ACTOR+PC_SPLIT_SOURCE,OWNER);
    fc_set_u32(ACTOR+PC_SPLIT_SOURCE_ID,41);
    fc_set_u32(ACTOR+PC_SPLIT_GRAVITY,300);
    fc_set_u8(ACTOR+PC_SPLIT_EFFECT,7);
    fc_set_u32(ACTOR+PC_SPLIT_SOURCE_CENTER,0x60000);
    seen.mask=10;
    seen.ray=0x100;
    seen.update=1;
    tick(0,5);
    assert(!fc_get_u32(ACTOR+PC_SPLIT_SOURCE));
    assert(seen.retired && seen.rays==1 && seen.traces==1 && seen.allocated==4);
    assert(seen.effects==2 && seen.codes[0]==7 && seen.codes[1]==8);
    assert(fc_get_u16(ACTOR+PC_ACTOR_HEALTH)==UINT16_MAX);
    assert(fc_get_u8(ACTOR+PC_FIELD_HIT_FLAGS)&FC_SPLIT_HIT);
    assert(!fc_get_u32(ACTOR+PC_ACTOR_X) && seen.end[0]);
    FcRandomState expected;
    fc_seed_streams(&expected,1234);
    for (unsigned lane=1;lane<=3;lane+=2) {
        uint32_t child=CHILD+256*lane;
        assert(seen.ids[lane/2]==child);
        assert(fc_get_u32(child+PC_ACTOR_ID)==100+lane);
        assert(fc_get_u32(child+PC_ACTOR_NEXT)==200+lane);
        assert(fc_get_u8(child+PC_SPLIT_SUBTYPE)==FC_SPLIT_CHILD);
        assert(fc_get_u8(child+PC_ACTOR_CHANNEL_HANDLE)==UINT8_MAX);
        uint32_t x=fc_draw(&expected.stream[0]).value;
        uint32_t y=fc_draw(&expected.stream[0]).value;
        uint32_t z=fc_draw(&expected.stream[0]).value;
        assert(fc_get_u32(child+PC_FIELD_VX)==0x8000+(x&16383));
        assert(fc_get_u32(child+PC_FIELD_VY)==0u-5-lane*8192-(y&8191));
        assert(fc_get_u32(child+PC_FIELD_VZ)==(lane==1?0:0x4000)+(z&16383));
    }
    assert(!memcmp(fc_random_state(),&expected,sizeof expected));

    setup();
    fc_set_u8(ACTOR+PC_SPLIT_SUBTYPE,FC_SPLIT_CHILD);
    fc_set_u32(ACTOR+PC_SPLIT_GRAVITY,300);
    tick(0,5);
    assert(!seen.allocated && fc_get_u32(ACTOR+PC_ACTOR_X)==seen.end[0]);
}

static void mines(void) {
    setup();
    fc_set_u32(ACTOR+PC_MINE_OWNER,OWNER);
    fc_set_u32(ACTOR+PC_MINE_OWNER_ID,42);
    fc_set_u16(ACTOR+PC_MINE_RADIUS,4096);
    fc_set_u8(ACTOR+PC_MINE_STATE,FC_MINE_SETTLED);
    fc_set_u32(PC_ACTIVE_COUNT,1);
    for (unsigned i=0;i<2;i++) {
        uint32_t actor=OTHER+256*i;
        fc_set_u32(PC_ACTIVE_SLOTS+4*i,actor);
        fc_set_u32(actor+PC_ACTOR_ID,i+1);
        fc_set_u32(actor+PC_ACTOR_BOUND_CENTER+4,0x10000);
    }
    seen.grow=1;
    seen.ray=0x100;
    tick(1,261);
    assert(seen.triggers==2 && seen.rays==1 && seen.floors==1);
    assert(fc_get_u8(ACTOR+PC_MINE_STATE)==FC_MINE_TRIGGERED);
    assert(fc_get_u8(ACTOR+PC_MINE_ANGLE)==5);
    assert(fc_get_u32(ACTOR+PC_MINE_REMAINING)==39);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Y)==seen.end[1]);

    setup();
    fc_set_u32(ACTOR+PC_MINE_REMAINING,99);
    fc_set_u32(ACTOR+PC_MOTION_SPEED,78);
    seen.ray=1;
    tick(1,4);
    assert(fc_get_u32(ACTOR+PC_ACTOR_X)==37 && fc_get_u32(ACTOR+PC_ACTOR_Z)==43);
    assert(fc_get_u32(ACTOR+PC_MINE_REMAINING)==99 && fc_get_u32(ACTOR+PC_MOTION_SPEED)==78);

    setup();
    seen.floor=0x10000;
    fc_set_u32(ACTOR+PC_FIELD_VX,1);
    fc_set_u32(ACTOR+PC_FIELD_VZ,1);
    fc_set_u32(ACTOR+PC_MINE_REMAINING,99);
    tick(1,3);
    assert(!seen.rays && seen.floors==1);
    assert(fc_get_u8(ACTOR+PC_MINE_STATE)==FC_MINE_SETTLED);
    assert(fc_get_u32(ACTOR+PC_MINE_REMAINING)==96 && !fc_get_u32(ACTOR+PC_MOTION_SPEED));

    setup();
    seen.floor=0x10001;
    fc_set_u32(ACTOR+PC_FIELD_VY,0u-8000);
    tick(1,1);
    assert(seen.rays==1 && seen.start[1]==seen.floor);
    assert(fc_get_u32(ACTOR+PC_FIELD_VY)==5000);
    assert(fc_get_u32(ACTOR+PC_FIELD_VX)==0x7000);
    assert(fc_get_u16(ACTOR+PC_ACTOR_HEALTH)==UINT16_MAX);
}

int main(void) {
    assert(fc_test_world_begin());
    shells();
    mines();
    fc_game_storage_end();
    return 0;
}
