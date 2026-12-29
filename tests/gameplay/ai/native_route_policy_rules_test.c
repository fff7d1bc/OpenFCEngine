/* A route starts north, then turns east. Plan at half distance or on
   the crossing itself. Exact arrivals must not interpolate a new pose. */
#include "record_setup.h"
#include "route_queries.h"
#include "initial_world.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    ACTOR=TEST_RECORD(0x100), ROUTE=TEST_RECORD(0x200), CFG=TEST_RECORD(0x300),
    GRAPH=TEST_RECORD(0x400), ENTRY=TEST_RECORD(0x500), HALF=512
};

static unsigned plans,draws;
static int early;
static uint32_t node(unsigned i) { return pc_route_node(GRAPH,i); }
static uint32_t draw(void) { ++draws;return 7; }

static void plan(int approaching) {
    assert(!plans && approaching==early);
    assert(fc_get_u16(ROUTE+PC_ROUTE_CURRENT)==1);
    assert(fc_get_u32(ROUTE+PC_ROUTE_PROGRESS)==(early?32u:64u)*256);
    ++plans;
}

void fc_stop_actor_sound(int sound) { (void)sound;abort(); }
uint32_t fc_run_expression(uint32_t p,uint32_t e,uint32_t v,uint32_t a) {
    (void)p;(void)e;(void)v;(void)a;abort();
}

static void start(void) {
    memset(fc_game_pointer(ACTOR),0,0x500);
    plans=draws=0;
    fc_set_u32(ENTRY,GRAPH-12);
    fc_set_u16(GRAPH+PC_ROUTE_COUNT,3);
    for (unsigned i=0;i<3;i++) {
        unsigned next=i<2?i+1:FC_NODE_UNUSED;
        fc_set_u32(node(i),(next<<22)|(FC_NODE_UNUSED<<12)|(FC_NODE_UNUSED<<2));
        fc_set_u16(node(i)+PC_NODE_TAIL,(FC_NODE_UNUSED<<6)+(i==1));
    }
    fc_set_u16(node(1)+PC_NODE_Z,64);
    fc_set_u16(node(2)+PC_NODE_Z,64);
    fc_set_u16(node(2)+PC_NODE_X,64);
    fc_set_u16(CFG+PC_ROUTE_CFG_SPEED,300);
    fc_set_u16(CFG+PC_ROUTE_CFG_FACTOR,4096);
    fc_start_route(CFG,ROUTE,ENTRY,ACTOR);
    assert(!plans && draws==1);
    assert(fc_get_u16(ROUTE+PC_ROUTE_CURRENT)==1);
    assert(fc_get_u16(ROUTE+PC_ROUTE_LENGTH)==64);
    assert(fc_get_u16(ROUTE+PC_ROUTE_PITCH)==4095);
    assert(fc_get_u16(ROUTE+PC_ROUTE_TARGET_SPEED)==16);
    fc_set_u32(ACTOR+PC_VEHICLE_SPEED,16);
}

static void cross(int planned) {
    early=planned;
    start();
    if (early) {
        assert(fc_update_route(ROUTE,HALF,ACTOR)==1);
        assert(plans==1 && draws==2);
        assert(fc_get_u16(ROUTE+PC_ROUTE_NEXT)==2);
        assert((fc_get_u32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN)==FC_ROUTE_APPROACH);
    }
    uint32_t before=fc_get_u32(ACTOR+PC_ACTOR_Z);
    uint32_t changed=fc_update_route(ROUTE,early?HALF:2*HALF,ACTOR);
    assert(changed==(early?0u:2u));
    assert(plans==1 && draws==2);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Z)==before);
    assert(fc_get_u16(ROUTE+PC_ROUTE_OLDER)==0 && fc_get_u16(ROUTE+PC_ROUTE_PREVIOUS)==1);
    assert(fc_get_u16(ROUTE+PC_ROUTE_CURRENT)==2 && (int16_t)fc_get_u16(ROUTE+PC_ROUTE_NEXT)==FC_ROUTE_PENDING);
    assert(fc_get_u32(ROUTE+PC_ROUTE_PROGRESS)==0 && fc_get_u16(ROUTE+PC_ROUTE_Z)==64);
    assert((fc_get_u8(node(1)+PC_NODE_TAIL)&15)==0 && (fc_get_u8(node(2)+PC_NODE_TAIL)&15)==1);
    if (early) {
        assert((fc_get_u32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN)==FC_ROUTE_DEPART);
        fc_sample_route_corner(ROUTE,0,ACTOR);
        assert(fc_get_u16(ROUTE+PC_ROUTE_YAW)==512);
    } else {
        assert(!(fc_get_u32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN));
        assert(fc_get_u16(ROUTE+PC_ROUTE_YAW)==1024);
    }
}

int main(void) {
    unsigned char *world=fc_test_world_begin();
    assert(world);
    fc_geo_math(world);
    fc_test_routes((FcRouteHooks){ .draw=draw, .plan=plan });
    cross(0);
    cross(1);
    /* Close the only exit. Decisions can be retried after a gate opens. */
    start();
    early=1;
    fc_set_u32(ROUTE+PC_ROUTE_PROGRESS,32*256);
    fc_set_u16(ACTOR+PC_ACTOR_INBOX,21+(2<<8));
    fc_set_u16(ACTOR+PC_ACTOR_INBOX+2,83);
    assert(!fc_update_route(ROUTE,0,ACTOR));
    assert(fc_get_u16(ACTOR+PC_ACTOR_INBOX)==83);
    fc_plan_route_segment(ROUTE,ACTOR,1);
    assert(plans==1 && draws==1);
    assert((int16_t)fc_get_u16(ROUTE+PC_ROUTE_NEXT)==FC_ROUTE_NO_SUCCESSOR);
    fc_set_u16(ACTOR+PC_ACTOR_INBOX+2,20+(2<<8));
    assert(!fc_update_route(ROUTE,0,ACTOR));
    plans=0;
    fc_plan_route_segment(ROUTE,ACTOR,1);
    assert(plans==1 && draws==2 && fc_get_u16(ROUTE+PC_ROUTE_NEXT)==2);
    puts("A right turn planned early or at the junction, then a closed exit reopened");
    fc_game_storage_end();
}
