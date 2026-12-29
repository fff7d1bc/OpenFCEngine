/* Follow a class 5 vehicle on a synthetic road through a four-way
   junction. Supply the draw stream and observe the live route and pose. */
#include "initial_world.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_animated_layout.h"
#include "platform/records.h"
#include "route_queries.h"
#include "wreckage_queries.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
static uint32_t draw(void) {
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

static uint32_t find_target(uint32_t source,FcTargetQuery query) {
    assert(source==VEHICLE && picks==1 && !searches && !draws);
    assert(query.field==4 && query.value==2 && query.mode==FC_SEARCH_RANGE);
    assert(query.range==0x30000 && query.cutoff==0xffff0000u && !query.prefer_priority);
    /* A fresh search sees an empty pointer but the previous ID. */
    assert(!fc_get_u32(ROUTE+PC_ROUTE_TARGET) && fc_get_u32(ROUTE+PC_ROUTE_TARGET_ID)==SAVED_ID);
    ++searches;
    return search_result;
}

static void retire(uint32_t actor) { (void)actor; abort(); }
void fc_stop_actor_sound(int sound) { (void)sound; abort(); }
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

uint32_t fc_move_vehicle(uint32_t actor,uint32_t elapsed);
static void tick(void) {
    unsigned before=centers;
    /* Empty model bounds must land at the translated origin. A basis
       sentinel distinguishes a facing change from position alone. */
    const uint32_t sentinel=0x5ea1face;
    fc_set_u32(VEHICLE+PC_ACTOR_BASIS,sentinel);
    fc_set_u32(VEHICLE+PC_ACTOR_BOUND_CENTER,sentinel);
    uint32_t changes=fc_move_vehicle(VEHICLE,ELAPSED);
    if (fc_get_u32(VEHICLE+PC_ACTOR_BASIS)!=sentinel) ++poses;
    if (fc_get_u32(VEHICLE+PC_ACTOR_BOUND_CENTER)!=sentinel) {
        ++centers;
        for (unsigned i=0;i<3;i++)
            assert(fc_get_u32(VEHICLE+PC_ACTOR_BOUND_CENTER+4*i)==fc_get_u32(VEHICLE+PC_ACTOR_X+4*i));
    }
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
    fc_set_u32(ROUTE+PC_ROUTE_FLAGS,4u<<24);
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

/* A cached next link reaches corner braking without a fresh ballot.
   Exercise all yaw gaps, starting near the wrap point. */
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
    fc_geo_math(angles_page);
    fc_test_routes((FcRouteHooks){ .draw=draw, .find=find_target, .retire=retire,
        .plan=fc_test_route_plan, .pick=fc_test_route_pick, .corner=fc_test_route_corner });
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
