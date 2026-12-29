/* One invented PA mission. The captain pays for a Dreadnought, a scheduled
   script spends the request, and the next spawn pass can create the actor.
   Use actual mission and actor services with a one-slot pool and a tiny
   actor handler. No mission data, model or audio is needed. */
#include "record_setup.h"
#include "resources/game_pool.h"
#include "resources/game_stream.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "math/native_rng.h"
#include "math/native_math.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/native_schedsvc.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "flight_queries.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/missions/native_progression.h"
#define FC_TEST_SPAWN_SELECTION
#include "script_program.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/actors/active_roster.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "platform/records.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static _Alignas(uint32_t) uint8_t ram[0x520000];
enum {
    WORLD=0x1000, CAPTAIN=0x2000, BRAIN=0x2200, TURRETS=0x3000, ACTOR=0x5000,
    REGISTRY=0x6000, ENTRY=0x6020, ORDER=0x6100, TEMPLATE=0x6200, RULES=0x7000,
    CHECK=0x8000, REQUEST=0x8020, ALLOW=0x8040, AFTER=0x8060,
    TEAM=2, NUMBER=41, GROUP=3, QUEUE=PC_SESSION_SPECIAL_QUEUE/4,
    POINTS=WORLD+PC_SESSION_CPU_POINTS, PAID=WORLD+PC_SESSION_SPECIAL_QUEUE,
    LIVE=ORDER+PC_ORDER_LIVE, FLAGS=ORDER+PC_ORDER_FLAGS, LEFT=ORDER+PC_ORDER_REMAINING
};
static unsigned requests,attempts,created,actions,released,announcements;

static unsigned counter(unsigned field) {
    return fc_get_u16(pc_order_counter(BRAIN+PC_ORDER_CPU_COUNTERS,GROUP-1,field));
}

/* Full home defense lets the captain patrol. Hold ordinary reservations
   at capacity to isolate the special payment and require zero draws. */
static void add_friendly(uint32_t actor,uint8_t kind) {
    fc_test_link_actor(actor);
    fc_set_u32(actor+PC_ACTOR_ID,actor);
    fc_set_u8(actor+PC_ACTOR_CLASS,kind);
    fc_set_u8(actor+PC_ACTOR_TEAM,TEAM);
}
static void setup(void) {
    memset(ram,0,sizeof ram);
    fc_test_seed_actor_serial(0);
    for (unsigned i=0;i<sizeof ram/65536;i++)
        fc_record_pages[i]=(FcRecordPage){ram+i*65536,sizeof ram-i*65536};
    fc_set_u32(PC_SESSION,WORLD);
    fc_set_u32(WORLD+PC_SESSION_MODE,FC_SESSION_ASSAULT);
    fc_set_u32(WORLD+PC_SESSION_LEVEL,6);
    fc_set_u32(WORLD+PC_SESSION_CPU_GROUND,20);
    fc_set_u32(WORLD+PC_SESSION_CPU_AIR,20);
    add_friendly(CAPTAIN,FC_CLASS_CAPTAIN);
    for (unsigned i=0;i<10;++i) add_friendly(TURRETS+512*i,FC_CLASS_TURRET);
    fc_set_u32(PC_CAPTAIN_ACTOR,CAPTAIN);
    fc_set_u32(CAPTAIN+PC_ACTOR_CAPTAIN_STATE,BRAIN);
    fc_set_u8(CAPTAIN+PC_AIRCRAFT_CADENCE+PC_CADENCE_FIELD,4);
    fc_set_u8(CAPTAIN+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
    fc_set_u8(BRAIN+PC_CAPTAIN_OTHER,1);

    /* Only the script connects this mission global to this template.
       Request first, then announce, then clear the global in both cases. */
#define LITERAL(n) (0x80u+(n))
    const uint8_t test[]={LITERAL(QUEUE),EX_READ_GLOBAL,LITERAL(0),EX_GREATER,0};
    const uint8_t send[]={LITERAL(NUMBER),LITERAL(FC_SPAWN_REQUEST),LITERAL(0),EX_SPAWN_ID,
                          LITERAL(9),EX_PRIORITY,LITERAL(0),LITERAL(QUEUE),EX_SET_GLOBAL,0};
    memcpy(ram+CHECK,test,sizeof test);
    memcpy(ram+REQUEST,send,sizeof send);
    ram[ALLOW]=LITERAL(1);
    fc_set_u32(PC_RULE_COUNT,1);
    fc_set_u32(PC_RULE_TABLE,RULES);
    fc_set_u32(pc_rule_field(RULES,0,FC_USES),UINT32_MAX);
    fc_set_u32(pc_rule_field(RULES,0,FC_PERIOD),4);
    fc_set_u32(pc_rule_field(RULES,0,FC_COUNTDOWN),1);
    fc_set_u32(pc_rule_field(RULES,0,FC_CONDITION),CHECK);
    fc_set_u32(pc_rule_field(RULES,0,FC_ACTION_PROGRAM),REQUEST);

    fc_set_u32(PC_ORDER_TABLE,REGISTRY);
    fc_set_u32(REGISTRY,1);
    fc_set_u32(REGISTRY+4,ENTRY);
    fc_set_u32(ENTRY+PC_ORDER_DESCRIPTOR,ORDER);
    fc_set_u32(ORDER+PC_ORDER_TEMPLATE,TEMPLATE);
    fc_set_u32(TEMPLATE,NUMBER);
    fc_set_u8(TEMPLATE+PC_ORDER_TEAM,TEAM);
    fc_set_u8(TEMPLATE+PC_ORDER_KIND,GROUP);
    fc_set_u16(ORDER+PC_ORDER_LIMIT,1);
    fc_set_u16(LEFT,UINT16_MAX);
    fc_set_u16(FLAGS,1); /* No periodic spawns. Script requests are still serviced. */
    fc_set_u32(ORDER+PC_ORDER_CONDITION,ALLOW);
    fc_set_u32(ORDER+PC_ORDER_REQUEST,FC_ACTOR_SQUAD);
}
static void pay(unsigned points,unsigned posts,unsigned balance,unsigned paid) {
    fc_set_u32(POINTS,points);
    uint32_t tail=fc_test_last_actor();
    fc_choose_captain_orders(CAPTAIN);
    assert(fc_get_u8(BRAIN+PC_CAPTAIN_MODE)==FC_SKY_PATROL);
    for (unsigned i=0;i<4;i++) assert(fc_get_u32(WORLD+PC_SESSION_OUTPOSTS+4*i)==(i<4-posts?0:TEAM));
    assert(fc_get_u32(POINTS)==balance && fc_get_u32(PAID)==paid && fc_test_last_actor()==tail);
    assert(counter(PC_ORDER_CREATED)==created && counter(PC_ORDER_RELEASED)==released);
    printf("%u points -> %u posts held, %u left, %u paid, %u live\n",
           points,posts,balance,paid,(unsigned)fc_get_u16(LIVE));
}

static uint32_t previous_tail;

/* The mission script still sees the paid word at both callbacks. */
int fc_queue_actor_message(uint32_t actor,uint32_t command,uint32_t value,int defer) {
    (void)actor; (void)command; (void)value; (void)defer;
    abort();
}
void fc_notify_actor_list(FcMessageSelector selector,uint32_t key,uint32_t command,uint32_t value) {
    (void)selector; (void)key; (void)command; (void)value;
    abort();
}
void fc_set_graph_node_flag(uint32_t graph,uint32_t close_node,uint32_t index) {
    (void)graph; (void)close_node; (void)index;
    abort();
}
void fc_edit_prop(uint32_t number,uint32_t command,uint32_t value) {
    (void)number; (void)command; (void)value;
    abort();
}
void fc_test_program(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner,int complete) {
    if (complete) return;
    assert(!event && initial==UINT32_MAX && !owner);
    if (program==ALLOW) {
        assert(fc_get_u32(ENTRY+PC_ORDER_DESCRIPTOR)==ORDER && !fc_get_u32(PAID));
        assert(fc_get_u16(FLAGS)==0x1001 && !fc_get_u16(LIVE));
        /* A script may redirect a subsequent request. This one must
           remain bound to the descriptor chosen before the predicate. */
        fc_set_u32(ENTRY+PC_ORDER_DESCRIPTOR,0);
        ++attempts;
    } else if (program==AFTER) {
        assert(fc_get_u32(previous_tail+PC_ACTOR_NEXT)==ACTOR && !fc_get_u32(ACTOR+PC_ACTOR_NEXT));
        assert(actions<created && fc_test_last_actor()==ACTOR);
        assert(fc_get_u32(ACTOR+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED);
        assert(!fc_get_u32(ENTRY+PC_ORDER_DESCRIPTOR));
        fc_set_u32(ENTRY+PC_ORDER_DESCRIPTOR,ORDER);
        ++actions;
    } else assert(program==CHECK || program==REQUEST);
}

void fc_test_spawn(FcSpawnSelection which,uint32_t selector,uint32_t entry,uint32_t method,uint32_t value) {
    assert(which==FC_LOOKUP_ID && selector==NUMBER && entry==ENTRY);
    assert(method==FC_SPAWN_REQUEST && !value);
    assert(fc_get_u32(PAID)==1 && fc_get_u16(FLAGS)==1 && requests==announcements);
    ++requests;
}
uint32_t fc_stream_first(uint32_t key) {
    assert(key==9 && fc_get_u32(PAID)==1 && requests==announcements+1);
    assert(fc_get_u16(FLAGS)==(fc_get_u16(LIVE)?1:0x1001));
    ++announcements;
    return 1;
}
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(bytes==512 && kind==3 && created==released);
    /* The order is live across allocation. Initializers must see this
       change to its resource table even on a reused actor slot. */
    fc_set_u32(ORDER+PC_ORDER_REQUEST+4,RULES);
    memset(ram+ACTOR,0,512);
    return ACTOR;
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    assert(target==FC_ACTOR_SQUAD && !message.extra);
    if (message.method==FC_ACTOR_SIZE_METHOD) {
        assert(!message.actor && !message.argument);
        /* Account before allocating. The initializer can replace the
           completion script but cannot append the actor prematurely. */
        assert(fc_get_u16(LIVE)==1);
        assert(counter(PC_ORDER_CREATED)==created+1 && counter(PC_ORDER_RELEASED)==released);
        assert(fc_get_u16(LEFT)==(created?0:UINT16_MAX));
        previous_tail=fc_test_last_actor();
        assert(previous_tail && !fc_get_u32(previous_tail+PC_ACTOR_NEXT));
        return 512;
    }
    if (message.method==FC_ACTOR_INIT_METHOD) {
        assert(message.actor==ACTOR && message.argument==ORDER+PC_ORDER_REQUEST);
        assert(!message.setup && !message.request && fc_actor_definition(message)==TEMPLATE);
        assert(fc_actor_references(message)==RULES && !fc_actor_hooks(message));
        assert(fc_test_last_actor()!=ACTOR && fc_get_u32(ACTOR+PC_ACTOR_ID)==fc_test_actor_serial());
        assert(!(fc_get_u32(ACTOR+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED));
        fc_set_u16(ACTOR+PC_ACTOR_NUMBER,fc_get_u32(TEMPLATE));
        fc_set_u8(ACTOR+PC_ACTOR_CLASS,FC_CLASS_SQUAD);
        fc_set_u8(ACTOR+PC_ACTOR_TEAM,fc_get_u8(TEMPLATE+PC_ORDER_TEAM));
        fc_set_u32(ACTOR+PC_ACTOR_X,0x180000); /* Outside the friendly escort scan. */
        fc_set_u32(ORDER+PC_ORDER_ACTION,AFTER);
        ++created;
    } else {
        assert(message.method==FC_ACTOR_RELEASE_METHOD && message.actor==ACTOR && !fc_get_u16(LIVE));
        assert(counter(PC_ORDER_RELEASED)==released+1);
        ++released;
    }
    return 0;
}
void fc_pool_free(uint32_t actor) {
    assert(actor==ACTOR && fc_test_last_actor()!=ACTOR && released==created);
}

/* Mirror the order in vl_after_views. A request accepted by the schedule
   misses this update's spawn service. */
static void update(unsigned elapsed) {
    fc_set_u32(PC_MISSION_DELTA,elapsed);
    fc_test_service_spawns(elapsed);
    fc_finish_actor_update();
}

static void paid_order(void) {
    setup();
    pay(100,3,10,0);
    setup();
    pay(169,4,49,0);
    setup();
    pay(170,4,0,1);
    update(1); /* countdown reaches exactly zero */
    assert(fc_get_u32(PAID)==1 && !requests && !attempts);
    update(1);
    assert(!fc_get_u32(PAID) && requests==1 && fc_get_u16(FLAGS)==0x1001 && !attempts && !fc_get_u16(LIVE));
    assert(!counter(PC_ORDER_CREATED));
    update(1);
    uint32_t first=fc_get_u32(ACTOR+PC_ACTOR_ID);
    assert(first==1 && fc_test_last_actor()==ACTOR && fc_get_u16(ACTOR+PC_ACTOR_NUMBER)==NUMBER);
    assert(actions==1 && attempts==1 && created==1 && fc_get_u16(FLAGS)==1 && fc_get_u16(LIVE)==1);
    printf("Mission request -> next spawn pass -> actor %u, one creation credited\n",first);

    pay(57,4,7,1);
    update(4);
    assert(requests==2 && announcements==2 && !fc_get_u32(PAID) && fc_get_u16(FLAGS)==1);
    update(4);
    assert(fc_get_u32(POINTS)==7 && fc_get_u16(LIVE)==1 && fc_get_u16(LEFT)==UINT16_MAX);
    assert(attempts==1 && created==1 && actions==1 && counter(PC_ORDER_CREATED)==1);
    assert(fc_test_last_actor()==ACTOR && fc_get_u32(ACTOR+PC_ACTOR_ID)==first);
    puts("Full point -> script clears the paid order, no new attempt or refund");

    /* Force retirement and reuse the exact same slot and low ID bits. */
    fc_set_u32(ACTOR+PC_ACTOR_ID,0);
    update(1);
    assert(released==1 && !fc_get_u16(LIVE) && fc_test_last_actor()!=ACTOR);
    fc_test_seed_actor_serial(0x10000);
    fc_set_u16(LEFT,1);
    fc_set_u32(ORDER+PC_ORDER_ACTION,0);
    fc_set_u32(ORDER+PC_ORDER_REQUEST+4,0);
    pay(50,4,0,1);
    update(4);
    assert(!fc_get_u32(PAID) && requests==3 && !fc_get_u16(LIVE));
    update(1);
    uint32_t next=fc_get_u32(ACTOR+PC_ACTOR_ID);
    assert(next==0x10001 && fc_test_last_actor()==ACTOR && fc_get_u16(LIVE)==1 && !fc_get_u16(LEFT));
    assert(counter(PC_ORDER_CREATED)==2 && counter(PC_ORDER_RELEASED)==1);
    assert(actions==2 && attempts==2 && created==2 && announcements==3);
    printf("Reused slot -> actor %u, two creations, one release, no uses left\n",next);
}

/* These scripted choices cannot draw or issue other commands. */
uint32_t fc_stream_append(uint32_t key) { (void)key; abort(); }
int fc_stream_request(uint32_t key,uint32_t actor,int force) {
    (void)key; (void)actor; (void)force; abort();
}
uint32_t fc_root_q16(uint32_t square) { (void)square; abort(); }
uint32_t fc_read_actor_attribute(uint32_t number,uint32_t field) { (void)number; (void)field; abort(); }
uint32_t fc_random_primary(void) { assert(0); return 0; }

int main(void) {
    fc_test_flight(&(FcFlightQueries){.draw=fc_random_primary});
    paid_order();
    return 0;
}
