/* Start at the aircraft and Sky Captain tick calls. Use the actual
   search clock, home selection, strategy scan, setters and shared flight.
   Hold speed at zero and observe the destination before steering. */
#include "gameplay/weapons/impact.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/combat/actor_search.h"
#include "rendering/models/animation.h"
#include "gameplay/physics/floor.h"
#include "platform/records.h"
#include "rendering/models/native_packed.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "math/native_rng.h"
#include "math/native_math.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/rewrite_flight.h"
#include "gameplay/ai/sky_captain.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/rewrite_session_layout.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint32_t memory[PC_CAPTAIN_ACTOR/4+1];
enum {
    SESSION=0x1000, CAPTAIN=0x1200, AIRCRAFT=0x1400, MODEL=0x1600, BOXES=0x1700,
    PLAYER=0x1800, PLAYER_STATE=0x1a00, DREADNOUGHT=0x2000, SECOND=0x2200,
    TURRETS=0x2400, TEAM=2, OPPONENT=1, ELAPSED=8,
    GUN=AIRCRAFT+PC_AIRCRAFT_CADENCE, TARGET=AIRCRAFT+PC_AIRCRAFT_TARGET,
    SAVED_ID=AIRCRAFT+PC_AIRCRAFT_TARGET_ID, MOVEMENT=AIRCRAFT+PC_AIRCRAFT_MOVEMENT,
    SEARCH=AIRCRAFT+PC_AIRCRAFT_SEARCH_TIMER, CHANGE=AIRCRAFT+PC_AIRCRAFT_MOVEMENT_TIMER,
    GOAL=AIRCRAFT+PC_AIRCRAFT_GOAL, ORIGIN=AIRCRAFT+PC_AIRCRAFT_ORIGIN,
    OLD_ID=0x12340037, LIVE_ID=0x56780037
};
static unsigned draws,searches,homes,decisions,services,vectors,poses;
static uint32_t search_result,destination[3];

static void setup(unsigned kind) {
    memset(memory,0,sizeof memory);
    for (unsigned i=0;i*65536<sizeof memory;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t *)memory+i*65536,sizeof memory-i*65536};
    draws=searches=homes=decisions=services=vectors=poses=0;
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(AIRCRAFT+PC_ACTOR_ID,1);
    fc_set_u8(AIRCRAFT+PC_ACTOR_CLASS,kind);
    fc_set_u32(AIRCRAFT+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u32(AIRCRAFT+PC_AIRCRAFT_UP_Y,0x10000);
    fc_set_u32(GOAL,0x30000);
    fc_set_u32(PLAYER+PC_ACTOR_ID,LIVE_ID);
    fc_set_u32(PLAYER+PC_ACTOR_X,0x10000);
    fc_set_u8(PLAYER+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
}

/* Home selection draws X then Z. The fifth word is a delay when a mode
   change picks another point. A search or a strategy reload uses word 1. */
uint32_t fc_random_primary(void) {
    static const uint32_t words[]={1025,1022,1027,1020,128};
    assert(draws<sizeof words/sizeof *words);
    return words[draws++];
}
uint32_t fc_find_target(uint32_t source,FcTargetQuery query) {
    assert(fc_get_u8(AIRCRAFT+PC_ACTOR_CLASS)==FC_CLASS_AIRCRAFT);
    assert(!searches && draws==1 && fc_get_u16(SEARCH)==901);
    ++searches;
    assert(source==AIRCRAFT && query.field==4);
    assert(query.value==OPPONENT && query.mode==2);
    assert(query.range==0x30000 && query.cutoff==0xffff0000u && !query.prefer_priority);
    return search_result;
}
void fc_test_home_goal(uint32_t actor,int complete) {
    assert(actor==AIRCRAFT && homes<2);
    if (!complete) {
        assert(draws==2*homes);
        assert(fc_get_u32(TARGET)==(homes?0:PLAYER) && fc_get_u32(SAVED_ID)==OLD_ID);
        assert(fc_get_u8(MOVEMENT)==FC_FLIGHT_NORMAL);
        return;
    }
    ++homes;
    assert(draws==2*homes && fc_get_u32(GOAL+4)==0x2000);
    assert(fc_get_u32(GOAL)==(homes==1?0x1000+10:0x1000+30));
    assert(fc_get_u32(GOAL+8)==(homes==1?0x3000-40:0x3000-80));
}

/* Observe the actual vector input. A returning aircraft can have both a
   target pointer and a stored goal, so the pointer alone is insufficient. */
uint32_t fc_ground_distance(const volatile uint32_t point[3],const volatile uint32_t origin[3]) {
    assert(!vectors && origin==fc_game_pointer(AIRCRAFT+PC_ACTOR_X));
    ++vectors;
    for (unsigned i=0;i<3;i++) destination[i]=point[i];
    return 0x10000;
}
static void check_destination(uint32_t point) {
    assert(vectors==1 && poses==1);
    for (unsigned i=0;i<3;i++) assert(destination[i]==fc_get_u32(point+4*i));
}

static void ordinary(void) {
    setup(FC_CLASS_AIRCRAFT);
    search_result=PLAYER;
    fc_set_u32(TARGET,PLAYER);
    fc_set_u32(SAVED_ID,OLD_ID);
    fc_set_u16(SEARCH,ELAPSED);
    fc_set_u16(CHANGE,2*ELAPSED);
    fc_set_u16(AIRCRAFT+PC_AIRCRAFT_HOME_INTERVAL,1024);
    fc_set_u32(ORIGIN,0x1000);
    fc_set_u32(ORIGIN+4,0x2000);
    fc_set_u32(ORIGIN+8,0x3000);
    fc_set_u16(AIRCRAFT+PC_AIRCRAFT_LIMIT_X,80);
    fc_set_u16(AIRCRAFT+PC_AIRCRAFT_LIMIT_Z,160);
    fc_set_u8(AIRCRAFT+PC_AIRCRAFT_SEARCH_FIELD,4);
    fc_set_u16(AIRCRAFT+PC_AIRCRAFT_SEARCH_VALUE,OPPONENT);
    fc_set_u8(AIRCRAFT+PC_AIRCRAFT_SEARCH_MODE,2);
    fc_set_u16(AIRCRAFT+PC_AIRCRAFT_SEARCH_RANGE,0x3000);
}

static void reused_slot(void) {
    ordinary();
    fc_set_u32(SAVED_ID,LIVE_ID);
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(PLAYER+PC_ACTOR_X);
    assert(!draws && !fc_get_u16(SEARCH) && fc_get_u16(CHANGE)==ELAPSED);

    ordinary();
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(GOAL);
    assert(!fc_get_u32(TARGET) && fc_get_u32(SAVED_ID)==OLD_ID);
    assert(fc_get_u8(MOVEMENT)==FC_FLIGHT_RETURNING && fc_get_u16(CHANGE)==1200);
    assert(homes==1 && draws==2 && !searches);
    printf("Reused slot, same low 16 bits -> home while old target is set, then clear, %u draws\n",draws);

    ordinary();
    fc_set_u16(CHANGE,ELAPSED-1);
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(GOAL);
    assert(homes==2 && draws==5 && fc_get_u16(CHANGE)==1152);
    assert(!fc_get_u32(TARGET) && fc_get_u32(SAVED_ID)==OLD_ID && fc_get_u8(MOVEMENT)==FC_FLIGHT_RETURNING);
    printf("Movement also expires -> second home after clearing, %u draws, %u ticks\n",draws,fc_get_u16(CHANGE));
}

static void absent_or_retired(void) {
    /* With no slot there is no target to lose. Keep the existing goal
       and the last identity until the next search. */
    ordinary();
    fc_set_u32(TARGET,0);
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(GOAL);
    assert(!searches && !draws && !homes && fc_get_u32(GOAL)==0x30000);
    assert(fc_get_u8(MOVEMENT)==FC_FLIGHT_RETURNING && fc_get_u16(CHANGE)==1200);
    assert(!fc_get_u32(TARGET) && fc_get_u32(SAVED_ID)==OLD_ID);

    /* Retirement clears the ID before the slot is swept. A retained
       pointer still triggers the home callback with that pointer set. */
    ordinary();
    fc_set_u32(PLAYER+PC_ACTOR_ID,0);
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(GOAL);
    assert(!searches && draws==2 && homes==1);
    assert(!fc_get_u32(TARGET) && fc_get_u32(SAVED_ID)==OLD_ID);

    /* Matching tagged identities still identify the same target. */
    ordinary();
    fc_set_u32(PLAYER+PC_ACTOR_ID,LIVE_ID|0x80000000u);
    fc_set_u32(SAVED_ID,LIVE_ID|0x80000000u);
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(PLAYER+PC_ACTOR_X);
    assert(!searches && !draws && !homes && fc_get_u32(TARGET)==PLAYER);
}

static void malformed_movement(void) {
    const uint8_t invalid[]={2,6,255};
    for (unsigned i=0;i<sizeof invalid;i++) {
        ordinary();
        fc_set_u32(SAVED_ID,LIVE_ID);
        fc_set_u8(MOVEMENT,invalid[i]);
        fc_update_aircraft(AIRCRAFT,ELAPSED);
        check_destination(GOAL);
        assert(!draws && !homes && !searches && fc_get_u32(TARGET)==PLAYER);
    }
}

static void search(void) {
    ordinary();
    fc_set_u16(SEARCH,ELAPSED-1);
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(PLAYER+PC_ACTOR_X);
    assert(searches==1 && draws==1 && fc_get_u32(TARGET)==PLAYER && fc_get_u32(SAVED_ID)==LIVE_ID);

    ordinary();
    fc_set_u16(SEARCH,ELAPSED-1);
    fc_set_u8(MOVEMENT,FC_FLIGHT_RETURNING);
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(GOAL);
    assert(searches==1 && draws==1 && fc_get_u32(TARGET)==PLAYER && fc_get_u32(SAVED_ID)==LIVE_ID);

    ordinary();
    fc_set_u16(SEARCH,ELAPSED-1);
    search_result=0;
    fc_update_aircraft(AIRCRAFT,ELAPSED);
    check_destination(GOAL);
    assert(searches==1 && draws==1 && !fc_get_u32(TARGET) && fc_get_u32(SAVED_ID)==OLD_ID);
    assert(fc_get_u8(MOVEMENT)==FC_FLIGHT_RETURNING && fc_get_u16(CHANGE)==1200);
}

/* The player is one unit away. Two opposing Dreadnoughts tie at two
   units on opposite sides. Ten friendly turrets at home allow patrol.
   No friendly Dreadnought competes with the special order. */
static void add_actor(unsigned actor,unsigned kind,unsigned side,unsigned x,unsigned id) {
    fc_set_u32(pc_actor_link_after(fc_get_u32(PC_ACTOR_TAIL)),actor);
    fc_set_u32(PC_ACTOR_TAIL,actor);
    fc_set_u32(PC_ACTIVE_COUNT,fc_get_u32(PC_ACTIVE_COUNT)+1);
    fc_set_u32(actor+PC_ACTOR_ID,id);
    fc_set_u8(actor+PC_ACTOR_CLASS,kind);
    fc_set_u8(actor+PC_ACTOR_TEAM,side);
    fc_set_u32(actor+PC_ACTOR_X,x);
}
static void patrol(unsigned health,unsigned range,unsigned points) {
    setup(FC_CLASS_CAPTAIN);
    add_actor(AIRCRAFT,FC_CLASS_CAPTAIN,TEAM,0,1);
    add_actor(PLAYER,FC_CLASS_PLAYER,OPPONENT,0x10000,LIVE_ID);
    add_actor(DREADNOUGHT,FC_CLASS_SQUAD,OPPONENT,0x20000,0x40000003);
    add_actor(SECOND,FC_CLASS_SQUAD,OPPONENT,0u-0x20000,0x40000004);
    for (unsigned i=0;i<10;i++) add_actor(TURRETS+0x200*i,FC_CLASS_TURRET,TEAM,0x140000,5+i);
    fc_set_u32(PC_PLAYER_ACTORS,PLAYER);
    fc_set_u32(PLAYER+PC_ACTOR_PLAYER,PLAYER_STATE);
    fc_set_u16(PLAYER+PC_ACTOR_HEALTH,health);
    fc_set_u16(PLAYER+PC_ACTOR_MAX_HEALTH,100);
    fc_set_u32(PC_CAPTAIN_ACTOR,AIRCRAFT);
    fc_set_u32(AIRCRAFT+PC_ACTOR_CAPTAIN_STATE,CAPTAIN);
    fc_set_u16(AIRCRAFT+PC_ACTOR_HEALTH,100);
    fc_set_u16(CAPTAIN+PC_CAPTAIN_THRESHOLD,50);
    fc_set_u32(CAPTAIN+PC_CAPTAIN_HOME,0x140000);
    fc_set_u8(CAPTAIN+PC_CAPTAIN_MODE,FC_SKY_PATROL);
    fc_set_u8(CAPTAIN+PC_CAPTAIN_OTHER,OPPONENT);
    fc_set_u32(GUN+PC_CADENCE_CONFIG,1);
    fc_set_u8(GUN+PC_CADENCE_FIELD,4);
    fc_set_u16(GUN+PC_CADENCE_RANGE,range);
    fc_set_u32(PC_MISSION_CLOCK,123);
    fc_set_u32(SESSION+PC_SESSION_LEVEL,9);
    fc_set_u32(SESSION+PC_SESSION_CPU_AIR,10);
    fc_set_u32(SESSION+PC_SESSION_CPU_POINTS,points);
}

/* Trigger a real scan only when the strategy countdown goes negative.
   The two exact fixed-point lengths suffice for this roster. */
void fc_test_captain_decision(uint32_t actor,int complete) {
    assert(actor==AIRCRAFT && !services);
    if (complete) { assert(decisions==1); return; }
    assert(!decisions && draws==1 && fc_get_u16(CAPTAIN+PC_CAPTAIN_COUNTDOWN)==129);
    ++decisions;
}
uint32_t fc_root_q16(uint32_t squared) {
    assert(squared==0x10000 || squared==0x40000);
    return squared==0x10000?0x10000:0x20000;
}

/* Both extra weapons run before shared flight. The embedded gun runs
   after travel. All three must see the selected aim and its full ID. */
static uint32_t expected_aim;
uint8_t fc_update_cadence(uint32_t controller,uint32_t elapsed,uint32_t actor,
                          uint32_t parent,uint32_t commit) {
    static const uint32_t order[]={CAPTAIN+PC_CAPTAIN_FIRST_WEAPON,CAPTAIN+PC_CAPTAIN_SECOND_WEAPON,GUN};
    assert(services<3 && controller==order[services] && vectors==(services==2));
    assert(elapsed==ELAPSED && actor==AIRCRAFT);
    assert(!parent && commit==1);
    assert(fc_get_u32(controller+PC_CADENCE_TARGET)==expected_aim);
    if (expected_aim) assert(fc_get_u32(controller+PC_CADENCE_TARGET_ID)==fc_get_u32(expected_aim+PC_ACTOR_ID));
    ++services;
    return 0;
}
void fc_test_aircraft_step(uint32_t actor,uint32_t elapsed) {
    assert(services==(fc_get_u8(AIRCRAFT+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN?2u:0u));
    assert(actor==AIRCRAFT && elapsed==ELAPSED);
}

static void captain_tick(uint32_t course,uint32_t aim,unsigned event) {
    expected_aim=aim;
    fc_update_captain(AIRCRAFT,ELAPSED);
    check_destination(course?course+PC_ACTOR_X:GOAL);
    assert(services==3 && !searches && !homes && !fc_get_u16(SEARCH) && !fc_get_u16(CHANGE));
    assert(fc_get_u8(MOVEMENT)==FC_FLIGHT_NORMAL && fc_get_u8(CAPTAIN+PC_CAPTAIN_MODE)==FC_SKY_PATROL);
    assert(fc_get_u32(TARGET)==course && fc_get_u32(SESSION+PC_SESSION_EVENT)==event);
    if (course) {
        assert(fc_get_u32(SAVED_ID)==fc_get_u32(course+PC_ACTOR_ID));
        assert(decisions==1 && draws==1);
    } else assert(!decisions && !draws && !fc_get_u16(CAPTAIN+PC_CAPTAIN_COUNTDOWN));
}

static void pursuit(void) {
    patrol(24,0x1800,0);
    fc_set_u16(CAPTAIN+PC_CAPTAIN_COUNTDOWN,ELAPSED);
    captain_tick(0,0,0);
    patrol(24,0x1800,0);
    captain_tick(PLAYER,PLAYER,3);
    puts("Player at 24/100 -> pursue and aim at player");

    patrol(25,0x1800,0);
    captain_tick(DREADNOUGHT,PLAYER,2);
    puts("Player at 25/100 -> pursue first tied Dreadnought, aim at player");
    patrol(25,0x2000,0);
    captain_tick(DREADNOUGHT,PLAYER,2);  /* exact range still misses */
    patrol(25,0x2001,0);
    captain_tick(DREADNOUGHT,DREADNOUGHT,0);
    puts("Extend range just past the Dreadnought -> pursue and aim at it");
}

static void spending(unsigned points,unsigned posts,unsigned balance,unsigned ordered) {
    patrol(25,0x1800,points);
    captain_tick(DREADNOUGHT,PLAYER,2);
    for (unsigned i=0;i<4;i++) assert(fc_get_u32(SESSION+PC_SESSION_OUTPOSTS+4*i)==(i<4-posts?0:TEAM));
    assert(fc_get_u32(CAPTAIN+PC_CAPTAIN_CLAIM_CLOCK)==123);
    assert(fc_get_u32(SESSION+PC_SESSION_CPU_POINTS)==balance);
    assert(fc_get_u32(SESSION+PC_SESSION_SPECIAL_QUEUE)==ordered);
    assert(fc_get_u32(PC_ACTIVE_COUNT)==14 && fc_get_u32(PC_ACTOR_TAIL)==TURRETS+9*0x200);
    printf("%u points -> %u posts, %u left, %u Dreadnought orders, unchanged roster\n",
           points,posts,balance,ordered);
}

/* Zero speed, flat ground, no animation, and no model updates. */
uint32_t fc_flight_height(uint32_t position) { (void)position; return 0; }
void fc_scale_point(volatile uint32_t *point,uint32_t factor,FcScaleAxes axes) {
    assert(point && axes==FC_SCALE_XYZ);
    (void)factor;
}
void fc_orientation(FcBasis kind,const volatile uint32_t axis[3],
                    const volatile uint32_t *hint,volatile uint32_t out[9],
                    const volatile uint16_t *roots) {
    assert(kind==FC_FORWARD_UP && axis==fc_game_pointer(AIRCRAFT+PC_AIRCRAFT_DIRECTION));
    assert(hint && out==fc_game_pointer(AIRCRAFT+PC_ACTOR_BASIS));
    (void)roots;
}
void fc_model_point(const void *pose,const void *point,void *out) {
    ++poses;
    assert(pose==fc_game_pointer(AIRCRAFT+PC_ACTOR_BASIS));
    assert(point==fc_game_pointer(BOXES+8));
    assert(out==fc_game_pointer(AIRCRAFT+PC_ACTOR_BOUND_CENTER));
}

/* Initialization, recovery turns and landing are outside this update. */
uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    (void)instance; (void)frame; abort();
}
void fc_emit_impact(uint8_t selector,uint32_t actor,const void *overrides,uint16_t mask,uint32_t mode) {
    (void)selector; (void)actor; (void)overrides; (void)mask; (void)mode;
    abort();
}
void fc_refresh_injury(uint32_t actor,int32_t previous) { (void)actor; (void)previous; abort(); }
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    (void)header; (void)state; (void)forward; (void)index; abort();
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    (void)actor; (void)state; (void)elapsed; (void)selector; abort();
}
void fc_sincos(uint32_t phase,const volatile uint16_t *quarter,
               volatile uint32_t *sine,volatile uint32_t *cosine) {
    (void)phase; (void)quarter; (void)sine; (void)cosine;
    abort();
}
void fc_retire_actor(uint32_t actor) { (void)actor; abort(); }
void fc_init_cadence(uint32_t settings,uint32_t weapon) {
    (void)settings; (void)weapon; abort();
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    (void)point; (void)normal; (void)material; (void)support;
    abort();
}
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    (void)program; (void)event; (void)initial; (void)owner; abort();
}
void fc_step(const volatile uint32_t base[3],const volatile uint32_t direction[3],
             uint32_t factor,volatile uint32_t out[3],FcStepPrecision precision) {
    (void)base; (void)direction; (void)factor; (void)out; (void)precision;
    abort();
}

int main(void) {
    reused_slot();
    absent_or_retired();
    search();
    malformed_movement();
    pursuit();
    spending(100,3,10,0);
    spending(169,4,49,0);
    spending(170,4,0,1);
    return 0;
}
