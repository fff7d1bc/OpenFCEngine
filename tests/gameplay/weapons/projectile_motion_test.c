/* Exercise live actor messages, the launch-to-fall crossing, and the
   mine's separate trigger, floor, ray and countdown decisions. */
#include "active_slots.h"
#include "record_setup.h"
#include <assert.h>
#include <stdlib.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "wreckage_queries.h"
#include "gameplay/combat/damage.h"
#include "gameplay/missions/mission_rules.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/terrain_ray.h"
#include "terrain_queries.h"
#include "projectile_events.h"
#include "projectile_traps.h"
#include "gameplay/weapons/projectile_launch.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "random_check.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/effects/effect_request.h"

enum {
    ACTOR=TEST_RECORD(0), OWNER=TEST_RECORD(0x1000), CHILD=TEST_RECORD(0x2000), OTHER=TEST_RECORD(0x3000),
    MODEL=TEST_RECORD(0x4000), BOXES=TEST_RECORD(0x5000), ROOTS=TEST_RECORD(0x10000)
};
static struct {
    uint32_t mask,ray,floor,grow,update;
    uint32_t allocated,effects,ids[4],codes[4],triggers,rays,floors;
    uint32_t start[3],end[3],retired;
} seen;

static void retire_actor(uint32_t actor) {
    assert(actor==ACTOR);
    seen.retired++;
}
uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }

static uint32_t allocate_actor(uint32_t bytes) {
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
    if (seen.grow && !seen.triggers) fc_test_set_active_count(2);
    seen.triggers++;
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    (void)actor; (void)state; (void)elapsed; (void)selector; abort();
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) { (void)instance; (void)frame; abort(); }
static uint32_t floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(!memcmp((const void *)point,fc_game_pointer(ACTOR+PC_ACTOR_X),12) && !normal && !material && !support);
    seen.floors++;
    return seen.floor;
}
static uint32_t cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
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
    fc_test_set_active_count(0);
    fc_set_u32(PC_NORM_TABLE,ROOTS);
    fc_set_u32(ACTOR+PC_ACTOR_MODEL,MODEL);
    fc_set_u16(ACTOR+PC_ACTOR_MODEL+PC_SHAPE_FRAME,UINT16_MAX);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u16(BOXES+8-16,137);
    fc_set_u16(BOXES+10-16,65533);
    fc_set_u16(BOXES+12-16,201);
    fc_wreckage_motion(73);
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
    fc_projectile_method(mine?FC_ACTOR_MINE:FC_ACTOR_SPLIT,message);
    check_projectile_center(ACTOR,BOXES+8-16);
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
    assert(seen.retired && seen.rays==1 && fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==16 && seen.allocated==4);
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
    assert(random_matches(&expected));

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
    fc_test_set_active_count(1);
    for (unsigned i=0;i<2;i++) {
        uint32_t actor=OTHER+256*i;
        fc_test_set_active_slot(i,actor);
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
    fc_test_terrain(floor_height,NULL,cast_ray,NULL);
    fc_test_projectile_events((FcProjectileEvents){.allocate=allocate_actor,.retire=retire_actor});
    shells();
    mines();
    fc_game_storage_end();
    return 0;
}
