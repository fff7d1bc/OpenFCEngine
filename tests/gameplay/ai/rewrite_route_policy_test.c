/* Drive a class 5 vehicle from the movement call in svc_cycle_tick.
   The route, travel and steering code runs against a synthetic graph.
   Supply the random words and stand in for the math tables and model. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_animated_layout.h"
#include "gameplay/ai/native_route_policy.h"
#include "gameplay/ai/rewrite_navigation.h"
#include "gameplay/ai/rewrite_travel.h"
#include "math/native_vector.h"

uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_cur_func;
ptrdiff_t g_mem_base;
static uint32_t memory[1024];
enum {
    VEHICLE=0x100, ROUTE=VEHICLE+PC_ANIMATED_ROUTE, GRAPH=0x300,
    MODEL=0x400, BOXES=0x500, STACK=0xe00,
    JUNCTION=0, A=1, B=2, C=3, D=4, ELAPSED=8
};
static unsigned draws,picks,samples,poses;
static uint32_t tie_word;
static int change_traffic;

static uint32_t node(unsigned i) { return pc_route_node(GRAPH,i); }

/* Preserve the engine's child boundaries. The decision must run once,
   before the selected node is published and before braking begins. */
void FC_ENTRY(fc_guest_routebranch)(void) {
    assert(MEM32(g_esp+4)==ROUTE && MEM32(g_esp+8)==ELAPSED);
    assert(MEM32(g_esp+12)==VEHICLE);
    fc_guest_routebranch();
}
void FC_ENTRY(fc_guest_routedrive)(void) { fc_guest_routedrive(); }
void FC_ENTRY(fc_guest_routestep)(void) {
    assert(MEM32(g_esp+12)==1);  /* planning before arrival */
    fc_guest_routestep();
}
void FC_ENTRY(fc_guest_routepick)(void) {
    assert(!picks && MEM32(g_esp+4)==ROUTE && MEM32(g_esp+8)==VEHICLE);
    assert(MEM32(g_esp+12)==JUNCTION);
    ++picks;
    fc_guest_routepick();
    assert((int16_t)MEM16(ROUTE+PC_ROUTE_NEXT)==FC_ROUTE_PENDING);
}
void FC_ENTRY(fc_guest_rng_draw_primary)(void) {
    assert(draws<3 && MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==100);
    assert(MEM32(VEHICLE+PC_VEHICLE_SPEED)==100);
    /* A high word on each draw must not affect the score. Loading C
       during its own draw also checks when the traffic byte is read. */
    if (!draws && change_traffic) MEM8(node(C)+PC_NODE_TAIL)=1;
    g_eax=draws==0?0xabcd003cu:draws==1?0x1234001eu:tie_word;
    ++draws;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_routecorner)(void) {
    assert(MEM32(g_esp+4)==ROUTE && MEM32(g_esp+12)==VEHICLE);
    ++samples;
    fc_guest_routecorner();
}

/* The next vector is horizontal. Only C (+X,+Z) and D (-X,0)
   are reachable in this example. Heading takes Z before X. */
void FC_ENTRY(fc_guest_length)(void) {
    uint32_t p=MEM32(g_esp+4);
    assert(p==ROUTE+PC_ROUTE_NEXT_X && !MEM32(p+4));
    FcApproximation length=fc_distance2(MEM32(p),MEM32(p+8));
    g_eax=length.major+length.correction;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_scale_xyz)(void) {
    uint32_t factor=MEM32(g_esp+4),p=MEM32(g_esp+8);
    for (unsigned i=0;i<12;i+=4) MEM32(p+i)=fc_fixed_product(MEM32(p+i),factor);
    g_esp+=4;
}
void FC_ENTRY(fc_guest_heading)(void) {
    int32_t z=(int32_t)MEM32(g_esp+4),x=(int32_t)MEM32(g_esp+8);
    if (x==0 && z>0) g_eax=0;              /* level pitch */
    else if (x>0 && x==z) g_eax=512u<<12;
    else if (x<0 && z==0) g_eax=0u-(1024u<<12);
    else abort();
    g_esp+=4;
}
void FC_ENTRY(fc_guest_sincos)(void) {
    if (MEM32(g_esp+12)==ROUTE+PC_ROUTE_DIRECTION_Z) {
        assert(MEM32(g_esp+8)==ROUTE+PC_ROUTE_DIRECTION_X);
        assert(MEM32(g_esp+4)==MEM16(ROUTE+PC_ROUTE_YAW));
    } else assert(MEM32(g_esp+12)==ROUTE+PC_ROUTE_DIRECTION_Y);
    g_esp+=4;
}
void FC_ENTRY(fc_guest_vehiclepose)(void) {
    assert(MEM32(g_esp+4)==VEHICLE);
    ++poses;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_model_point)(void) {
    assert(MEM32(g_esp+4)==VEHICLE+PC_ACTOR_BASIS);
    assert(MEM32(g_esp+8)==BOXES+8);
    assert(MEM32(g_esp+12)==VEHICLE+PC_ACTOR_BOUND_CENTER);
    g_esp+=4;
}

/* Other policies, commands and travel modes are outside this trip. */
void FC_ENTRY(fc_guest_remove_pair)(void) { abort(); }
void FC_ENTRY(fc_guest_common_actor_method)(void) { abort(); }
void FC_ENTRY(fc_guest_modelrequest)(void) { abort(); }
void FC_ENTRY(fc_guest_frame_bounds)(void) { abort(); }
void FC_ENTRY(fc_guest_clip_select)(void) { abort(); }
void FC_ENTRY(fc_guest_clip_step)(void) { abort(); }
void FC_ENTRY(fc_guest_retireactor)(void) { abort(); }
void FC_ENTRY(fc_guest_lock_range)(void) { abort(); }
void FC_ENTRY(fc_guest_selectactor)(void) { abort(); }
void FC_ENTRY(fc_guest_worldbasis)(void) { abort(); }
void FC_ENTRY(fc_guest_exponent)(void) { abort(); }
void FC_ENTRY(fc_guest_routecommand)(void) { abort(); }
void FC_ENTRY(fc_guest_routerise)(void) { abort(); }
void FC_ENTRY(fc_guest_routenode)(void) { abort(); }
void FC_ENTRY(fc_guest_floorquery)(void) { abort(); }
void FC_ENTRY(fc_guest_floorshift)(void) { abort(); }
void FC_ENTRY(fc_guest_mission_expression)(void) { abort(); }
void FC_ENTRY(fc_guest_dot)(void) { abort(); }

static void fork_road(unsigned traffic,unsigned tie) {
    memset(memory,0,sizeof memory);
    g_mem_base=(ptrdiff_t)memory;
    draws=picks=samples=poses=0;
    tie_word=tie;
    change_traffic=0;
    MEM8(VEHICLE+PC_ACTOR_CLASS)=FC_CLASS_ANIMATED;
    MEM32(VEHICLE+PC_ACTOR_ID)=0x12345678;
    MEM32(VEHICLE+PC_ACTOR_MODEL)=MODEL;
    MEM32(MODEL+PC_MODEL_CONTACT_BOXES)=BOXES;
    MEM32(ROUTE+PC_ROUTE_GRAPH)=GRAPH;
    MEM16(GRAPH+PC_ROUTE_COUNT)=5;
    MEM32(node(JUNCTION)+PC_NODE_LINKS)=(A<<22)|(B<<12)|(C<<2);
    MEM16(node(JUNCTION)+PC_NODE_TAIL)=(D<<6)|1;
    MEM8(node(B)+PC_NODE_LINKS)=FC_NODE_CLOSED;
    MEM8(node(C)+PC_NODE_TAIL)=traffic;
    MEM16(node(C)+PC_NODE_X)=MEM16(node(C)+PC_NODE_Z)=128;
    MEM16(node(D)+PC_NODE_X)=(uint16_t)-128;
    MEM16(ROUTE+PC_ROUTE_PREVIOUS)=A;
    MEM16(ROUTE+PC_ROUTE_OLDER)=UINT16_MAX;
    MEM16(ROUTE+PC_ROUTE_CURRENT)=JUNCTION;
    MEM16(ROUTE+PC_ROUTE_NEXT)=(uint16_t)FC_ROUTE_PENDING;
    MEM16(ROUTE+PC_ROUTE_Z)=(uint16_t)-128;
    MEM16(ROUTE+PC_ROUTE_DZ)=MEM16(ROUTE+PC_ROUTE_LENGTH)=128;
    MEM16(ROUTE+PC_ROUTE_SPEED_FACTOR)=2048;
    MEM16(ROUTE+PC_ROUTE_ACCEL)=MEM16(ROUTE+PC_ROUTE_DECEL)=20;
    MEM16(ROUTE+PC_ROUTE_SPEED)=MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)=100;
    MEM32(VEHICLE+PC_VEHICLE_SPEED)=100;
    /* Reach exactly half the incoming segment on the first update. */
    MEM32(ROUTE+PC_ROUTE_PROGRESS)=64*256-100*ELAPSED;
}

static void tick(void) {
    g_esp=STACK;
    MEM32(STACK)=RECOMP_RETADDR;
    MEM32(STACK+4)=FC_ACTOR_TICK_METHOD;
    MEM32(STACK+8)=VEHICLE;
    MEM32(STACK+12)=ELAPSED;
    fc_guest_routecontact();
    assert(g_esp==STACK+4 && MEM32(VEHICLE+PC_ACTOR_ID)==0x12345678);
}

static void follow(unsigned tie,unsigned next,int turn,unsigned target,int heading) {
    fork_road(1,tie);
    tick();
    assert(picks==1 && draws==3 && !samples && !poses);
    assert(MEM16(ROUTE+PC_ROUTE_NEXT)==next);
    assert((int16_t)MEM16(ROUTE+PC_ROUTE_YAW_CHANGE)==turn);
    assert(MEM16(ROUTE+PC_ROUTE_TURN_EXTENT)==64 && MEM16(ROUTE+PC_ROUTE_YAW)==0);
    assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==target);
    assert(MEM32(VEHICLE+PC_VEHICLE_SPEED)==100);
    assert(MEM32(ROUTE+PC_ROUTE_PROGRESS)==64*256);
    tick();
    assert(picks==1 && draws==3 && samples==1 && poses==1);
    assert(MEM16(ROUTE+PC_ROUTE_YAW)==(heading&4095));
    assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==target);
    assert(MEM32(VEHICLE+PC_VEHICLE_SPEED)==90);
    assert(MEM32(ROUTE+PC_ROUTE_PROGRESS)==64*256+90*ELAPSED);
    printf("Tie draw %u -> %c, yaw change %+d, target %u, speed 100 then 90, first steering step %+d\n",
           tie,'A'+next-A,turn,target,heading);

    /* Continue through the bend. The new target on leaving the turn
       also takes effect on a later update. */
    unsigned ticks=2;
    while (MEM32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN) {
        ++ticks;
        assert(ticks<100);
        tick();
    }
    assert(picks==1 && draws==3 && MEM16(ROUTE+PC_ROUTE_CURRENT)==next);
    assert((MEM8(node(JUNCTION)+PC_NODE_TAIL)&15)==0);
    assert((MEM8(node(next)+PC_NODE_TAIL)&15)==(next==C?2:1));
    assert(MEM16(ROUTE+PC_ROUTE_YAW)==(turn&4095));
    assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==100);
    assert(MEM32(VEHICLE+PC_VEHICLE_SPEED)==target);
}

static void four_exits(void) {
    follow(0,C,512,75,11);
    follow(1,D,-1024,50,-23);
    fork_road(0,1);
    tick();
    assert(draws==2 && MEM16(ROUTE+PC_ROUTE_NEXT)==C);
    fork_road(0,1);
    change_traffic=1;
    tick();
    assert(draws==3 && MEM16(ROUTE+PC_ROUTE_NEXT)==D);
    fork_road(1,0);
    MEM8(node(C)+PC_NODE_LINKS)=FC_NODE_CLOSED;
    tick();
    assert(draws==1 && MEM16(ROUTE+PC_ROUTE_NEXT)==D);
}

/* A cached next link reaches drive_corner_rate without a fresh ballot.
   Exercise the caller for every yaw gap checked by corner_speed in
   native_route_policy_rules_test.c, starting near the wrap point. */
static void cached_turn(unsigned gap) {
    fork_road(1,0);
    MEM16(ROUTE+PC_ROUTE_NEXT)=C;
    MEM32(ROUTE+PC_ROUTE_FLAGS)=FC_ROUTE_APPROACH;
    MEM16(ROUTE+PC_ROUTE_START_YAW)=3979;
    MEM16(ROUTE+PC_ROUTE_NEXT_YAW)=(3979+gap)&4095;
}

static void corner_speed(void) {
    for (unsigned gap=0;gap<4096;gap++) {
        cached_turn(gap);
        tick();
        unsigned arc=gap>2048?4096-gap:gap;
        unsigned target=arc>=1024?50:100*(2048-arc)/2048;
        assert(!draws && !picks && !samples);
        assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==target);
        assert(MEM32(VEHICLE+PC_VEHICLE_SPEED)==100);
        assert(!!(MEM32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN_SPEED)==!!gap);
    }
    fork_road(1,0);
    MEM32(ROUTE+PC_ROUTE_FLAGS)=FC_ROUTE_QUARTER_SPEED;
    tick();
    assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==25);
    cached_turn(0);
    MEM32(ROUTE+PC_ROUTE_FLAGS)|=FC_ROUTE_QUARTER_SPEED;
    tick();
    assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==100);

    /* A factor of 4096 latches the turn without rewriting the existing
       target. A later change of factor cannot restart the same turn. */
    cached_turn(512);
    MEM16(ROUTE+PC_ROUTE_SPEED_FACTOR)=4096;
    MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)=80;
    tick();
    assert(MEM32(ROUTE+PC_ROUTE_FLAGS)&FC_ROUTE_TURN_SPEED);
    assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==80);
    MEM16(ROUTE+PC_ROUTE_SPEED_FACTOR)=2048;
    tick();
    assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==80);

    /* A zero target falls below the late minimum. A timer protects
       that target, but does not stop braking on the following tick. */
    for (unsigned held=0;held<2;held++) {
        cached_turn(1024);
        MEM16(ROUTE+PC_ROUTE_SPEED_FACTOR)=0;
        MEM16(ROUTE+PC_ROUTE_TIMER)=held?3*ELAPSED:0;
        tick();
        assert(MEM16(ROUTE+PC_ROUTE_TARGET_SPEED)==(held?0:100));
        tick();
        assert(MEM32(VEHICLE+PC_VEHICLE_SPEED)==(held?90:100));
    }
}

int main(void) {
    four_exits();
    corner_speed();
    return 0;
}
