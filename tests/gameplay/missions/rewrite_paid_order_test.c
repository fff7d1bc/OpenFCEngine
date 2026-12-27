/* One invented PA mission. The captain pays for a Dreadnought, a scheduled
   script spends the request, and the next spawn pass can create the actor.
   Use actual mission and actor services with a one-slot pool and a tiny
   actor handler. No mission data, model or audio is needed. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/native_schedsvc.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/actors/rewrite_schedsvc.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/sky_captain.h"
#include "gameplay/ai/sky_captain_rules.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/missions/native_spawns.h"
#include "gameplay/missions/rewrite_spawns.h"
#include "gameplay/scripts/native_expression.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_schedule.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"

uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_cur_func;
uint32_t g_icall_trace[ICALL_TRACE_SIZE],g_icall_from[ICALL_TRACE_SIZE],g_icall_trace_idx,g_icall_count;
ptrdiff_t g_mem_base;
static _Alignas(uint32_t) uint8_t ram[0x520000];
enum {
    WORLD=0x1000, CAPTAIN=0x2000, BRAIN=0x2200, TURRETS=0x3000, ACTOR=0x5000,
    REGISTRY=0x6000, ENTRY=0x6020, ORDER=0x6100, TEMPLATE=0x6200, RULES=0x7000,
    CHECK=0x8000, REQUEST=0x8020, ALLOW=0x8040, AFTER=0x8060, STACK=0x10000,
    TEAM=2, NUMBER=41, HANDLER=0x30000, GROUP=3, QUEUE=PC_SESSION_SPECIAL_QUEUE/4,
    POINTS=WORLD+PC_SESSION_CPU_POINTS, PAID=WORLD+PC_SESSION_SPECIAL_QUEUE,
    LIVE=ORDER+PC_ORDER_LIVE, FLAGS=ORDER+PC_ORDER_FLAGS, LEFT=ORDER+PC_ORDER_REMAINING
};
static unsigned requests,attempts,created,actions,released,announcements;

static unsigned counter(unsigned field) {
    return MEM16(pc_order_counter(BRAIN+PC_ORDER_CPU_COUNTERS,GROUP-1,field));
}
static uint32_t arg(unsigned n) { return MEM32(g_esp+4*n); }
static void run(void (*method)(void),uint32_t first) {
    g_esp=STACK;
    MEM32(STACK)=RECOMP_RETADDR;
    MEM32(STACK+4)=first;
    method();
    assert(g_esp==STACK+4);
}

/* Full home defense lets the captain patrol. Hold ordinary reservations
   at capacity to isolate the special payment and require zero draws. */
static void add_friendly(uint32_t actor,uint8_t kind) {
    MEM32(pc_actor_link_after(MEM32(PC_ACTOR_TAIL)))=actor;
    MEM32(PC_ACTOR_TAIL)=actor;
    MEM32(actor+PC_ACTOR_ID)=actor;
    MEM8(actor+PC_ACTOR_CLASS)=kind;
    MEM8(actor+PC_ACTOR_TEAM)=TEAM;
}
static void setup(void) {
    memset(ram,0,sizeof ram);
    g_mem_base=(ptrdiff_t)ram;
    MEM32(PC_SESSION)=WORLD;
    MEM32(WORLD+PC_SESSION_MODE)=FC_SESSION_ASSAULT;
    MEM32(WORLD+PC_SESSION_LEVEL)=6;
    MEM32(WORLD+PC_SESSION_CPU_GROUND)=FC_SKY_UNIT_LIMIT;
    MEM32(WORLD+PC_SESSION_CPU_AIR)=FC_SKY_UNIT_LIMIT;
    add_friendly(CAPTAIN,FC_CLASS_CAPTAIN);
    for (unsigned i=0;i<10;++i) add_friendly(TURRETS+512*i,FC_CLASS_TURRET);
    MEM32(PC_CAPTAIN_ACTOR)=CAPTAIN;
    MEM32(CAPTAIN+PC_ACTOR_CAPTAIN_STATE)=BRAIN;
    MEM8(CAPTAIN+PC_AIRCRAFT_CADENCE+PC_CADENCE_FIELD)=4;
    MEM8(CAPTAIN+PC_AIRCRAFT_MOVEMENT)=FC_FLIGHT_RETURNING;
    MEM8(BRAIN+PC_CAPTAIN_OTHER)=1;

    /* Only the script connects this mission global to this template.
       Request first, then announce, then clear the global in both cases. */
#define LITERAL(n) (0x80u+(n))
    const uint8_t test[]={LITERAL(QUEUE),EX_READ_GLOBAL,LITERAL(0),EX_GREATER,0};
    const uint8_t send[]={LITERAL(NUMBER),LITERAL(FC_SPAWN_REQUEST),LITERAL(0),EX_SPAWN_ID,
                          LITERAL(9),EX_PRIORITY,LITERAL(0),LITERAL(QUEUE),EX_SET_GLOBAL,0};
    memcpy(ram+CHECK,test,sizeof test);
    memcpy(ram+REQUEST,send,sizeof send);
    ram[ALLOW]=LITERAL(1);
    MEM32(PC_RULE_COUNT)=1;
    MEM32(PC_RULE_TABLE)=RULES;
    MEM32(pc_rule_field(RULES,0,FC_USES))=UINT32_MAX;
    MEM32(pc_rule_field(RULES,0,FC_PERIOD))=4;
    MEM32(pc_rule_field(RULES,0,FC_COUNTDOWN))=1;
    MEM32(pc_rule_field(RULES,0,FC_CONDITION))=CHECK;
    MEM32(pc_rule_field(RULES,0,FC_ACTION_PROGRAM))=REQUEST;

    MEM32(PC_ORDER_TABLE)=REGISTRY;
    MEM32(REGISTRY)=1;
    MEM32(REGISTRY+4)=ENTRY;
    MEM32(ENTRY+PC_ORDER_DESCRIPTOR)=ORDER;
    MEM32(ORDER+PC_ORDER_TEMPLATE)=TEMPLATE;
    MEM32(TEMPLATE)=NUMBER;
    MEM8(TEMPLATE+PC_ORDER_TEAM)=TEAM;
    MEM8(TEMPLATE+PC_ORDER_KIND)=GROUP;
    MEM16(ORDER+PC_ORDER_LIMIT)=1;
    MEM16(LEFT)=UINT16_MAX;
    MEM16(FLAGS)=1; /* No periodic spawns. Script requests are still serviced. */
    MEM32(ORDER+PC_ORDER_CONDITION)=ALLOW;
    MEM32(ORDER+PC_ORDER_REQUEST)=HANDLER;
}
static void pay(unsigned points,unsigned posts,unsigned balance,unsigned paid) {
    MEM32(POINTS)=points;
    uint32_t tail=MEM32(PC_ACTOR_TAIL);
    run(fc_guest_strategy,CAPTAIN);
    assert(MEM8(BRAIN+PC_CAPTAIN_MODE)==FC_SKY_PATROL);
    for (unsigned i=0;i<4;i++) assert(MEM32(WORLD+PC_SESSION_OUTPOSTS+4*i)==(i<4-posts?0:TEAM));
    assert(MEM32(POINTS)==balance && MEM32(PAID)==paid && MEM32(PC_ACTOR_TAIL)==tail);
    assert(counter(PC_ORDER_CREATED)==created && counter(PC_ORDER_RELEASED)==released);
    printf("%u points -> %u posts held, %u left, %u paid, %u live\n",
           points,posts,balance,paid,(unsigned)MEM16(LIVE));
}

/* The mission script still sees the paid word at both callbacks. */
void FC_ENTRY(fc_guest_mission_expression)(void) {
    uint32_t program=arg(1);
    if (program==AFTER) {
        assert(actions<created && MEM32(PC_ACTOR_TAIL)==ACTOR);
        assert(MEM32(ACTOR+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED);
        ++actions;
    } else assert(program==CHECK || program==REQUEST || program==ALLOW);
    fc_guest_mission_expression();
}
void FC_ENTRY(fc_guest_spawn_id)(void) {
    assert(arg(1)==NUMBER && arg(2)==FC_SPAWN_REQUEST && arg(3)==0);
    fc_guest_spawn_id();
}
void FC_ENTRY(fc_guest_spawn_apply)(void) {
    assert(arg(1)==ENTRY && arg(2)==FC_SPAWN_REQUEST && arg(3)==0);
    assert(MEM32(PAID)==1 && MEM16(FLAGS)==1 && requests==announcements);
    ++requests;
    fc_guest_spawn_apply();
}
void FC_ENTRY(fc_guest_streamfirst)(void) {
    assert(arg(1)==9 && MEM32(PAID)==1 && requests==announcements+1);
    assert(MEM16(FLAGS)==(MEM16(LIVE)?1:0x1001));
    ++announcements;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_requestactor)(void) {
    assert(arg(1)==ENTRY && arg(2)==0 && !MEM32(PAID));
    assert(MEM16(FLAGS)==0x1001 && !MEM16(LIVE));
    ++attempts;
    fc_guest_requestactor();
}

/* The constructor sees the live count and CPU credit before it allocates.
   Initialization sees its serial before append. Replace the completion
   script during initialization so that caching the old one fails. */
void FC_ENTRY(fc_guest_createordered)(void) {
    assert(arg(1)==ORDER+PC_ORDER_REQUEST && MEM16(LIVE)==1);
    assert(counter(PC_ORDER_CREATED)==created+1 && counter(PC_ORDER_RELEASED)==released);
    assert(MEM16(LEFT)==(created?0:UINT16_MAX));
    uint32_t previous=MEM32(PC_ACTOR_TAIL);
    assert(previous && !MEM32(previous+PC_ACTOR_NEXT));
    fc_guest_createordered();
    assert(MEM32(previous+PC_ACTOR_NEXT)==ACTOR && !MEM32(ACTOR+PC_ACTOR_NEXT));
    assert(g_eax==MEM32(ACTOR+PC_ACTOR_ID));
}
void FC_ENTRY(fc_guest_poolalloc)(void) {
    assert(arg(1)==512 && arg(2)==3 && created==released);
    memset(ram+ACTOR,0,512);
    g_eax=ACTOR;
    g_esp+=4;
}
static void actor_method(void) {
    if (arg(1)==FC_ACTOR_SIZE_METHOD) g_eax=512;
    else if (arg(1)==FC_ACTOR_INIT_METHOD) {
        assert(arg(2)==ACTOR && arg(3)==ORDER+PC_ORDER_REQUEST);
        assert(MEM32(PC_ACTOR_TAIL)!=ACTOR && MEM32(ACTOR+PC_ACTOR_ID)==MEM32(PC_ACTOR_SERIAL));
        assert(!(MEM32(ACTOR+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED));
        MEM16(ACTOR+PC_ACTOR_NUMBER)=MEM32(TEMPLATE);
        MEM8(ACTOR+PC_ACTOR_CLASS)=FC_CLASS_SQUAD;
        MEM8(ACTOR+PC_ACTOR_TEAM)=MEM8(TEMPLATE+PC_ORDER_TEAM);
        MEM32(ACTOR+PC_ACTOR_X)=0x180000; /* Outside the friendly escort scan. */
        MEM32(ORDER+PC_ORDER_ACTION)=AFTER;
        ++created;
    } else {
        assert(arg(1)==FC_ACTOR_RELEASE_METHOD && arg(2)==ACTOR && !MEM16(LIVE));
        assert(counter(PC_ORDER_RELEASED)==released+1);
        ++released;
    }
    g_esp+=4;
}
recomp_func_t recomp_lookup_manual(uint32_t address) { assert(address==HANDLER); return actor_method; }
recomp_func_t recomp_lookup(uint32_t address) { (void)address; abort(); }
recomp_func_t recomp_lookup_import(uint32_t address) { (void)address; abort(); }
void FC_ENTRY(fc_guest_releaseactor)(void) { assert(arg(1)==ACTOR); fc_guest_releaseactor(); }
void FC_ENTRY(fc_guest_poolfree)(void) {
    assert(arg(1)==ACTOR && MEM32(PC_ACTOR_TAIL)!=ACTOR && released==created);
    g_esp+=4;
}

/* Mirror the order in vl_after_views. A request accepted by the schedule
   misses this update's spawn service. */
static void update(unsigned elapsed) {
    run(fc_guest_spawn_service,elapsed);
    run(fc_guest_mission_schedule,elapsed);
    run(fc_guest_sweepactors,0);
}

static void paid_order(void) {
    setup();
    pay(100,3,10,0);
    setup();
    pay(169,4,49,0);
    setup();
    pay(170,4,0,1);
    update(1); /* countdown reaches exactly zero */
    assert(MEM32(PAID)==1 && !requests && !attempts);
    update(1);
    assert(!MEM32(PAID) && requests==1 && MEM16(FLAGS)==0x1001 && !attempts && !MEM16(LIVE));
    assert(!counter(PC_ORDER_CREATED));
    update(1);
    uint32_t first=MEM32(ACTOR+PC_ACTOR_ID);
    assert(first==1 && MEM32(PC_ACTOR_TAIL)==ACTOR && MEM16(ACTOR+PC_ACTOR_NUMBER)==NUMBER);
    assert(actions==1 && attempts==1 && created==1 && MEM16(FLAGS)==1 && MEM16(LIVE)==1);
    printf("Mission request -> next spawn pass -> actor %u, one creation credited\n",first);

    pay(57,4,7,1);
    update(4);
    assert(requests==2 && announcements==2 && !MEM32(PAID) && MEM16(FLAGS)==1);
    update(4);
    assert(MEM32(POINTS)==7 && MEM16(LIVE)==1 && MEM16(LEFT)==UINT16_MAX);
    assert(attempts==1 && created==1 && actions==1 && counter(PC_ORDER_CREATED)==1);
    assert(MEM32(PC_ACTOR_TAIL)==ACTOR && MEM32(ACTOR+PC_ACTOR_ID)==first);
    puts("Full point -> script clears the paid order, no new attempt or refund");

    /* Force retirement and reuse the exact same slot and low ID bits. */
    MEM32(ACTOR+PC_ACTOR_ID)=0;
    update(1);
    assert(released==1 && !MEM16(LIVE) && MEM32(PC_ACTOR_TAIL)!=ACTOR);
    MEM32(PC_ACTOR_SERIAL)=0x10000;
    MEM16(LEFT)=1;
    MEM32(ORDER+PC_ORDER_ACTION)=0;
    pay(50,4,0,1);
    update(4);
    assert(!MEM32(PAID) && requests==3 && !MEM16(LIVE));
    update(1);
    uint32_t next=MEM32(ACTOR+PC_ACTOR_ID);
    assert(next==0x10001 && MEM32(PC_ACTOR_TAIL)==ACTOR && MEM16(LIVE)==1 && !MEM16(LEFT));
    assert(counter(PC_ORDER_CREATED)==2 && counter(PC_ORDER_RELEASED)==1);
    assert(actions==2 && attempts==2 && created==2 && announcements==3);
    printf("Reused slot -> actor %u, two creations, one release, no uses left\n",next);
}

/* These scripted choices cannot draw or issue other commands. */
#define UNREACHED(child) void child(void) { abort(); }
UNREACHED(FC_ENTRY(fc_guest_streamappend))
UNREACHED(FC_ENTRY(fc_guest_streamrequest))
UNREACHED(FC_ENTRY(fc_guest_sqrt_q16))
UNREACHED(FC_ENTRY(fc_guest_message_admit))
UNREACHED(FC_ENTRY(fc_guest_message_number))
UNREACHED(FC_ENTRY(fc_guest_message_group))
UNREACHED(FC_ENTRY(fc_guest_message_team))
UNREACHED(FC_ENTRY(fc_guest_findactor))
UNREACHED(FC_ENTRY(fc_guest_rng_draw_primary))
UNREACHED(FC_ENTRY(fc_guest_set_graph_node_flag))
UNREACHED(FC_ENTRY(fc_guest_spawn_group))
UNREACHED(FC_ENTRY(fc_guest_editprop))
void FC_ENTRY(fc_guest_set_sky_captain_goal)(void) { fc_guest_set_sky_captain_goal(); }
void FC_ENTRY(fc_guest_weapon_target)(void) { fc_guest_weapon_target(); }
void FC_ENTRY(fc_guest_move_target)(void) { fc_guest_move_target(); }

int main(void) {
    paid_order();
    return 0;
}
