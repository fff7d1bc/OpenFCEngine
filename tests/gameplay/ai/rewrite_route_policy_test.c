/* Drive a class 5 vehicle from the movement call in svc_cycle_tick.
   The route, travel and steering code runs against a synthetic graph.
   Supply the random words and stand in for the math tables and model. */
#include "gameplay/combat/actor_search.h"
#include "rendering/models/animation.h"
#include "gameplay/physics/floor.h"
#include "platform/game_memory.h"
#include "rendering/models/native_packed.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "math/native_rng.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform/records.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/actors/rewrite_animated_layout.h"
#include "gameplay/ai/native_route_policy.h"
#include "gameplay/ai/rewrite_navigation.h"
#include "gameplay/ai/rewrite_travel.h"
#include "math/native_vector.h"

/* Synthetic angle tables in the same page as both lookup keys. */
static _Alignas(uint32_t) uint8_t angles_page[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={[0x48]={angles_page,sizeof angles_page}};
static uint32_t memory[1024];
enum {
    VEHICLE=0x100, ROUTE=VEHICLE+PC_ANIMATED_ROUTE, GRAPH=0x300,
    MODEL=0x400, BOXES=0x500, CACHED=0x600, FOUND=0x700,
    SAVED_ID=0x12340037, REUSED_ID=0x56780037, FOUND_ID=0x56780038,
    JUNCTION=0, A=1, B=2, C=3, D=4, ELAPSED=8
};
static unsigned draws,picks,samples,poses,centers;
static unsigned searches;
static uint32_t search_result;
static uint32_t tie_word;
static int change_traffic;

static uint32_t node(unsigned i) { return pc_route_node(GRAPH,i); }

/* The decision runs once, before the next node is published and before
   braking begins. Check the real order on both sides of selection. */
void fc_test_route_plan(int approaching) {
    assert(approaching);
}
void fc_test_route_pick(uint32_t route,uint32_t actor,uint32_t junction,int complete) {
    assert(route==ROUTE && actor==VEHICLE && junction==JUNCTION);
    assert((int16_t)fc_get_u16(ROUTE+PC_ROUTE_NEXT)==FC_ROUTE_PENDING);
    if (!complete) { assert(!picks); ++picks; }
    else assert(picks==1);
}
uint32_t fc_random_primary(void) {
    assert(draws<3 && fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==100);
    assert(fc_get_u32(VEHICLE+PC_VEHICLE_SPEED)==100);
    /* A high word on each draw must not affect the score. Loading C
       during its own draw also checks when the traffic byte is read. */
    if (!draws && change_traffic) fc_set_u8(node(C)+PC_NODE_TAIL,1);
    uint32_t word=draws==0?0xabcd003cu:draws==1?0x1234001eu:tie_word;
    ++draws;
    return word;
}
void fc_test_route_corner(uint32_t route,uint32_t actor) {
    assert(route==ROUTE && actor==VEHICLE);
    ++samples;
}

/* The next vector is horizontal. Only C (+X,+Z) and D (-X,0)
   are reachable in this example. Heading takes Z before X. */
uint32_t fc_vector_length(const volatile uint32_t point[3]) {
    assert(point==fc_game_pointer(ROUTE+PC_ROUTE_NEXT_X) && !point[1]);
    return fc_distance_value(fc_distance2(point[0],point[2]));
}
void fc_scale_point(volatile uint32_t *point,uint32_t factor,FcScaleAxes axes) {
    assert(point==fc_game_pointer(ROUTE+PC_ROUTE_NEXT_X) && axes==FC_SCALE_XYZ);
    for (unsigned i=0;i<3;i++) point[i]=fc_fixed_product(point[i],factor);
}
uint32_t fc_heading(uint32_t z,uint32_t x,const volatile uint32_t *knots) {
    assert(knots && knots==pc_bearing_knots());
    if (!x && (int32_t)z>0) return 0; /* level pitch */
    if ((int32_t)x>0 && x==z) return 512u<<12;
    if ((int32_t)x<0 && !z) return 0u-(1024u<<12);
    abort();
}
void fc_sincos(uint32_t phase,const volatile uint16_t *quarter,
               volatile uint32_t *sine,volatile uint32_t *cosine) {
    assert(quarter && quarter==pc_quarter_wave());
    if (cosine==fc_game_pointer(ROUTE+PC_ROUTE_DIRECTION_Z)) {
        assert(sine==fc_game_pointer(ROUTE+PC_ROUTE_DIRECTION_X));
        assert(phase==fc_get_u16(ROUTE+PC_ROUTE_YAW));
    } else assert(cosine==fc_game_pointer(ROUTE+PC_ROUTE_DIRECTION_Y));
}
void fc_vehicle_pose(uint32_t actor) {
    assert(actor==VEHICLE);
    ++poses;
}
void fc_model_point(const void *pose,const void *point,void *out) {
    assert(pose==fc_game_pointer(VEHICLE+PC_ACTOR_BASIS));
    assert(point==fc_game_pointer(BOXES+8));
    assert(out==fc_game_pointer(VEHICLE+PC_ACTOR_BOUND_CENTER));
    ++centers;
}

uint32_t fc_find_target(uint32_t source,FcTargetQuery query) {
    assert(source==VEHICLE && picks==1 && !searches && !draws);
    assert(query.field==4 && query.value==2 && query.mode==FC_SEARCH_RANGE);
    assert(query.range==0x30000 && query.cutoff==0xffff0000u && !query.prefer_priority);
    /* A fresh search sees an empty pointer but the previous ID. */
    assert(!fc_get_u32(ROUTE+PC_ROUTE_TARGET) && fc_get_u32(ROUTE+PC_ROUTE_TARGET_ID)==SAVED_ID);
    ++searches;
    return search_result;
}

/* Other policies, commands and travel modes are outside this trip. */
void fc_test_compact(uint32_t actor,unsigned index) { (void)actor; (void)index; abort(); }
uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    (void)instance; (void)frame; abort();
}
uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    (void)state; (void)index; (void)request; (void)flags; abort();
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    (void)actor; (void)state; (void)elapsed; (void)selector; abort();
}
void fc_retire_actor(uint32_t actor) { (void)actor; abort(); }
void fc_rotate_axes(volatile uint32_t basis[9],FcRotationSpace space,
                    uint32_t yaw,uint32_t pitch,uint32_t roll,
                    const volatile uint16_t *quarter) {
    (void)basis; (void)space; (void)yaw; (void)pitch; (void)roll; (void)quarter;
    abort();
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    (void)point; (void)normal; (void)material; (void)support;
    abort();
}
uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    (void)point; (void)rank;
    abort();
}
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    (void)program; (void)event; (void)initial; (void)owner; abort();
}

static void fork_road(unsigned traffic,unsigned tie) {
    memset(memory,0,sizeof memory);
    fc_record_pages[0]=(FcRecordPage){(uint8_t*)memory+0*65536,sizeof memory-0*65536};
    draws=picks=samples=poses=searches=0;
    search_result=0;
    tie_word=tie;
    change_traffic=0;
    fc_set_u8(VEHICLE+PC_ACTOR_CLASS,FC_CLASS_ANIMATED);
    fc_set_u32(VEHICLE+PC_ACTOR_ID,0x12345678);
    fc_set_u32(VEHICLE+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u32(ROUTE+PC_ROUTE_GRAPH,GRAPH);
    fc_set_u16(GRAPH+PC_ROUTE_COUNT,5);
    fc_set_u32(node(JUNCTION)+PC_NODE_LINKS,(A<<22)|(B<<12)|(C<<2));
    fc_set_u16(node(JUNCTION)+PC_NODE_TAIL,(D<<6)|1);
    fc_set_u8(node(B)+PC_NODE_LINKS,FC_NODE_CLOSED);
    fc_set_u8(node(C)+PC_NODE_TAIL,traffic);
    fc_set_u16(node(C)+PC_NODE_Z,128);
    fc_set_u16(node(C)+PC_NODE_X,128);
    fc_set_u16(node(D)+PC_NODE_X,(uint16_t)-128);
    fc_set_u16(ROUTE+PC_ROUTE_PREVIOUS,A);
    fc_set_u16(ROUTE+PC_ROUTE_OLDER,UINT16_MAX);
    fc_set_u16(ROUTE+PC_ROUTE_CURRENT,JUNCTION);
    fc_set_u16(ROUTE+PC_ROUTE_NEXT,(uint16_t)FC_ROUTE_PENDING);
    fc_set_u16(ROUTE+PC_ROUTE_Z,(uint16_t)-128);
    fc_set_u16(ROUTE+PC_ROUTE_LENGTH,128);
    fc_set_u16(ROUTE+PC_ROUTE_DZ,128);
    fc_set_u16(ROUTE+PC_ROUTE_SPEED_FACTOR,2048);
    fc_set_u16(ROUTE+PC_ROUTE_DECEL,20);
    fc_set_u16(ROUTE+PC_ROUTE_ACCEL,20);
    fc_set_u16(ROUTE+PC_ROUTE_TARGET_SPEED,100);
    fc_set_u16(ROUTE+PC_ROUTE_SPEED,100);
    fc_set_u32(VEHICLE+PC_VEHICLE_SPEED,100);
    /* Reach exactly half the incoming segment on the first update. */
    fc_set_u32(ROUTE+PC_ROUTE_PROGRESS,64*256-100*ELAPSED);
}

static void tick(void) {
    unsigned before=centers;
    uint32_t changes=fc_move_vehicle(VEHICLE,ELAPSED);
    assert(centers==before+!!changes);
    assert(fc_get_u32(VEHICLE+PC_ACTOR_ID)==0x12345678);
}

static void follow(unsigned tie,unsigned next,int turn,unsigned target,int heading) {
    fork_road(1,tie);
    tick();
    assert(picks==1 && draws==3 && !samples && !poses);
    assert(fc_get_u16(ROUTE+PC_ROUTE_NEXT)==next);
    assert((int16_t)fc_get_u16(ROUTE+PC_ROUTE_YAW_CHANGE)==turn);
    assert(fc_get_u16(ROUTE+PC_ROUTE_TURN_EXTENT)==64 && fc_get_u16(ROUTE+PC_ROUTE_YAW)==0);
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==target);
    assert(fc_get_u32(VEHICLE+PC_VEHICLE_SPEED)==100);
    assert(fc_get_u32(ROUTE+PC_ROUTE_PROGRESS)==64*256);
    tick();
    assert(picks==1 && draws==3 && samples==1 && poses==1);
    assert(fc_get_u16(ROUTE+PC_ROUTE_YAW)==(heading&4095));
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==target);
    assert(fc_get_u32(VEHICLE+PC_VEHICLE_SPEED)==90);
    assert(fc_get_u32(ROUTE+PC_ROUTE_PROGRESS)==64*256+90*ELAPSED);
    printf("Tie draw %u -> %c, yaw change %+d, target %u, speed 100 then 90, first steering step %+d\n",
           tie,'A'+next-A,turn,target,heading);

    /* Continue through the bend. The new target on leaving the turn
       also takes effect on a later update. */
    unsigned ticks=2;
    while (fc_get_u32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN) {
        ++ticks;
        assert(ticks<100);
        tick();
    }
    assert(picks==1 && draws==3 && fc_get_u16(ROUTE+PC_ROUTE_CURRENT)==next);
    assert((fc_get_u8(node(JUNCTION)+PC_NODE_TAIL)&15)==0);
    assert((fc_get_u8(node(next)+PC_NODE_TAIL)&15)==(next==C?2:1));
    assert(fc_get_u16(ROUTE+PC_ROUTE_YAW)==(turn&4095));
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==100);
    assert(fc_get_u32(VEHICLE+PC_VEHICLE_SPEED)==target);
}

/* These vehicles share the road code. Only a patrol leaves its
   interpolation fraction in the tag of the next linked wreck. */
static uint8_t road_tag(enum FcActorHandler kind,int planned,uint32_t elapsed) {
    fork_road(0,1);
    fc_set_u32(VEHICLE+PC_ACTOR_METHOD,kind);
    fc_set_u16(ROUTE+PC_ROUTE_LENGTH,126);
    if (planned) fc_set_u16(ROUTE+PC_ROUTE_NEXT,C);
    fc_wreckage_motion(73);
    fc_update_route(ROUTE,elapsed,VEHICLE);
    assert(picks==(!planned && elapsed));
    return fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0);
}

static void wreckage(void) {
    assert(road_tag(FC_ACTOR_RIG,1,ELAPSED)==32);
    assert(road_tag(FC_ACTOR_ANIMATED,1,ELAPSED)==73);
    assert(!road_tag(FC_ACTOR_ANIMATED,0,ELAPSED));
    assert(!road_tag(FC_ACTOR_CARRIER,1,0));
    assert(road_tag(FC_ACTOR_FORCE,1,ELAPSED)==73);
}

static void four_exits(void) {
    follow(0,C,512,75,11);
    follow(1,D,-1024,50,-23);
    fork_road(0,1);
    tick();
    assert(draws==2 && fc_get_u16(ROUTE+PC_ROUTE_NEXT)==C);
    fork_road(0,1);
    change_traffic=1;
    tick();
    assert(draws==3 && fc_get_u16(ROUTE+PC_ROUTE_NEXT)==D);
    fork_road(1,0);
    fc_set_u8(node(C)+PC_NODE_LINKS,FC_NODE_CLOSED);
    tick();
    assert(draws==1 && fc_get_u16(ROUTE+PC_ROUTE_NEXT)==D);
}

/* The old slot is east of the fork. A new search finds a different actor
   west of it. Reusing the slot changes the identity, not its position. */
static void seek_actor(uint32_t cached,uint32_t current_id,uint32_t found) {
    fork_road(0,0);
    fc_set_u32(ROUTE+PC_ROUTE_FLAGS,fc_route_set_mode(0,4));
    fc_set_u16(ROUTE+PC_ROUTE_RANGE,0x3000);
    fc_set_u16(ROUTE+PC_ROUTE_SELECTOR,2);
    fc_set_u32(ROUTE+PC_ROUTE_TARGET,cached);
    fc_set_u32(ROUTE+PC_ROUTE_TARGET_ID,SAVED_ID);
    fc_set_u32(CACHED+PC_ACTOR_ID,current_id);
    fc_set_u32(CACHED+PC_ACTOR_X,128u<<8);
    fc_set_u32(FOUND+PC_ACTOR_ID,FOUND_ID);
    fc_set_u32(FOUND+PC_ACTOR_X,0u-(128u<<8));
    search_result=found;
    tick();
    assert(picks==1);
}

static void route_targets(void) {
    /* Empty and matching slots both require a fresh search. */
    for (unsigned present=0;present<2;present++) {
        seek_actor(present?CACHED:0,SAVED_ID,FOUND);
        assert(searches==1 && !draws && fc_get_u16(ROUTE+PC_ROUTE_NEXT)==D);
        assert(fc_get_u32(ROUTE+PC_ROUTE_TARGET)==FOUND && fc_get_u32(ROUTE+PC_ROUTE_TARGET_ID)==FOUND_ID);
    }

    /* A mismatched ID keeps the old pointer and scores its live position.
       Even a cleared identity still leaves this slot in use. */
    for (unsigned reused=0;reused<2;reused++) {
        seek_actor(CACHED,reused?REUSED_ID:0,FOUND);
        assert(!searches && !draws && fc_get_u16(ROUTE+PC_ROUTE_NEXT)==C);
        assert(fc_get_u32(ROUTE+PC_ROUTE_TARGET)==CACHED && fc_get_u32(ROUTE+PC_ROUTE_TARGET_ID)==SAVED_ID);
    }

    /* A miss keeps the old ID and draws once per eligible exit. */
    seek_actor(CACHED,SAVED_ID,0);
    assert(searches==1 && draws==2 && fc_get_u16(ROUTE+PC_ROUTE_NEXT)==C);
    assert(!fc_get_u32(ROUTE+PC_ROUTE_TARGET) && fc_get_u32(ROUTE+PC_ROUTE_TARGET_ID)==SAVED_ID);
}

/* A cached next link reaches drive_corner_rate without a fresh ballot.
   Exercise the caller for every yaw gap checked by corner_speed in
   native_route_policy_rules_test.c, starting near the wrap point. */
static void cached_turn(unsigned gap) {
    fork_road(1,0);
    fc_set_u16(ROUTE+PC_ROUTE_NEXT,C);
    fc_set_u32(ROUTE+PC_ROUTE_FLAGS,FC_ROUTE_APPROACH);
    fc_set_u16(ROUTE+PC_ROUTE_START_YAW,3979);
    fc_set_u16(ROUTE+PC_ROUTE_NEXT_YAW,(3979+gap)&4095);
}

static void corner_speed(void) {
    for (unsigned gap=0;gap<4096;gap++) {
        cached_turn(gap);
        tick();
        unsigned arc=gap>2048?4096-gap:gap;
        unsigned target=arc>=1024?50:100*(2048-arc)/2048;
        assert(!draws && !picks && !samples);
        assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==target);
        assert(fc_get_u32(VEHICLE+PC_VEHICLE_SPEED)==100);
        assert(!!(fc_get_u32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN_SPEED)==!!gap);
    }
    fork_road(1,0);
    fc_set_u32(ROUTE+PC_ROUTE_FLAGS,FC_ROUTE_QUARTER_SPEED);
    tick();
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==25);
    cached_turn(0);
    fc_set_u32(ROUTE+PC_ROUTE_FLAGS,fc_get_u32(ROUTE+PC_ROUTE_FLAGS)|FC_ROUTE_QUARTER_SPEED);
    tick();
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==100);

    /* A factor of 4096 latches the turn without rewriting the existing
       target. A later change of factor cannot restart the same turn. */
    cached_turn(512);
    fc_set_u16(ROUTE+PC_ROUTE_SPEED_FACTOR,4096);
    fc_set_u16(ROUTE+PC_ROUTE_TARGET_SPEED,80);
    tick();
    assert(fc_get_u32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN_SPEED);
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==80);
    fc_set_u16(ROUTE+PC_ROUTE_SPEED_FACTOR,2048);
    tick();
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==80);

    /* A zero target falls below the late minimum. A timer protects
       that target, but does not stop braking on the following tick. */
    for (unsigned held=0;held<2;held++) {
        cached_turn(1024);
        fc_set_u16(ROUTE+PC_ROUTE_SPEED_FACTOR,0);
        fc_set_u16(ROUTE+PC_ROUTE_TIMER,held?3*ELAPSED:0);
        tick();
        assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==(held?0:100));
        tick();
        assert(fc_get_u32(VEHICLE+PC_VEHICLE_SPEED)==(held?90:100));
    }
}

int main(void) {
    wreckage();
    four_exits();
    route_targets();
    corner_speed();
    /* A parked vehicle with no height correction skips the bounds
       refresh. The field release rule observes that distinction. */
    fork_road(1,0);
    fc_set_u32(ROUTE+PC_ROUTE_FLAGS,FC_ROUTE_VERTICAL);
    fc_set_u16(ROUTE+PC_ROUTE_HEIGHT,0);
    unsigned before=centers;
    tick();
    assert(centers==before);
    return 0;
}
