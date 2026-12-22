/* Start at the tick calls in fly_command and lead_command. Use the actual
   search clock, home selection, strategy scan, setters and shared flight.
   Hold speed at zero and observe the destination before steering. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/rewrite_flight.h"
#include "gameplay/ai/sky_captain.h"
#include "gameplay/combat/rewrite_combat.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/rewrite_session_layout.h"

uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_cur_func;
ptrdiff_t g_mem_base;
static uint32_t memory[PC_CAPTAIN_ACTOR/4+1];
enum {
    SESSION=0x1000, CAPTAIN=0x1200, AIRCRAFT=0x1400, MODEL=0x1600, BOXES=0x1700,
    PLAYER=0x1800, PLAYER_STATE=0x1a00, DREADNOUGHT=0x2000, SECOND=0x2200,
    TURRETS=0x2400, STACK=0x5000, TEAM=2, OPPONENT=1, ELAPSED=8,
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
    g_mem_base=(ptrdiff_t)memory;
    g_esp=STACK;
    MEM32(STACK+4)=FC_ACTOR_TICK_METHOD;
    MEM32(STACK+8)=AIRCRAFT;
    MEM32(STACK+12)=ELAPSED;
    draws=searches=homes=decisions=services=vectors=poses=0;
    MEM32(PC_SESSION)=SESSION;
    MEM32(AIRCRAFT+PC_ACTOR_ID)=1;
    MEM8(AIRCRAFT+PC_ACTOR_CLASS)=kind;
    MEM32(AIRCRAFT+PC_ACTOR_MODEL)=MODEL;
    MEM32(MODEL+PC_MODEL_CONTACT_BOXES)=BOXES;
    MEM32(AIRCRAFT+PC_AIRCRAFT_UP_Y)=0x10000;
    MEM32(GOAL)=0x30000;
    MEM32(PLAYER+PC_ACTOR_ID)=LIVE_ID;
    MEM32(PLAYER+PC_ACTOR_X)=0x10000;
    MEM8(PLAYER+PC_ACTOR_CLASS)=FC_CLASS_PLAYER;
}

/* Home selection draws X then Z. The fifth word is a delay when a mode
   change picks another point. A search or a strategy reload uses word 1. */
void FC_ENTRY(fc_guest_rng_draw_primary)(void) {
    static const uint32_t words[]={1025,1022,1027,1020,128};
    assert(draws<sizeof words/sizeof *words);
    g_eax=words[draws++];
    g_esp+=4;
}
void FC_ENTRY(fc_guest_selectactor)(void) {
    assert(MEM8(AIRCRAFT+PC_ACTOR_CLASS)==FC_CLASS_AIRCRAFT);
    assert(!searches && draws==1 && MEM16(SEARCH)==901);
    ++searches;
    assert(MEM32(g_esp+4)==AIRCRAFT && MEM32(g_esp+8)==4);
    assert(MEM32(g_esp+12)==OPPONENT && MEM32(g_esp+16)==2);
    assert(MEM32(g_esp+20)==0x30000 && MEM32(g_esp+24)==0xffff0000u && !MEM32(g_esp+28));
    g_eax=search_result;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_homepoint)(void) {
    assert(MEM32(g_esp+4)==AIRCRAFT && homes<2 && draws==2*homes);
    assert(MEM32(TARGET)==(homes?0:PLAYER) && MEM32(SAVED_ID)==OLD_ID);
    assert(MEM8(MOVEMENT)==FC_FLIGHT_NORMAL);
    fc_guest_homepoint();
    ++homes;
    assert(draws==2*homes && MEM32(GOAL+4)==0x2000);
    assert(MEM32(GOAL)==(homes==1?0x1000+10:0x1000+30));
    assert(MEM32(GOAL+8)==(homes==1?0x3000-40:0x3000-80));
}

/* Observe the actual vector input. A returning aircraft can have both a
   target pointer and a stored goal, so the pointer alone is insufficient. */
void FC_ENTRY(fc_guest_ground_separation)(void) {
    uint32_t point=MEM32(g_esp+4);
    assert(!vectors && MEM32(g_esp+8)==AIRCRAFT+PC_ACTOR_X);
    ++vectors;
    for (unsigned i=0;i<3;i++) destination[i]=MEM32(point+4*i);
    g_eax=0x10000;
    g_esp+=4;
}
static void check_destination(uint32_t point) {
    assert(g_esp==STACK+4 && vectors==1 && poses==1);
    for (unsigned i=0;i<3;i++) assert(destination[i]==MEM32(point+4*i));
}

static void ordinary(void) {
    setup(FC_CLASS_AIRCRAFT);
    search_result=PLAYER;
    MEM32(TARGET)=PLAYER;
    MEM32(SAVED_ID)=OLD_ID;
    MEM16(SEARCH)=ELAPSED;
    MEM16(CHANGE)=2*ELAPSED;
    MEM16(AIRCRAFT+PC_AIRCRAFT_HOME_INTERVAL)=1024;
    MEM32(ORIGIN)=0x1000;
    MEM32(ORIGIN+4)=0x2000;
    MEM32(ORIGIN+8)=0x3000;
    MEM16(AIRCRAFT+PC_AIRCRAFT_LIMIT_X)=80;
    MEM16(AIRCRAFT+PC_AIRCRAFT_LIMIT_Z)=160;
    MEM8(AIRCRAFT+PC_AIRCRAFT_SEARCH_FIELD)=4;
    MEM16(AIRCRAFT+PC_AIRCRAFT_SEARCH_VALUE)=OPPONENT;
    MEM8(AIRCRAFT+PC_AIRCRAFT_SEARCH_MODE)=2;
    MEM16(AIRCRAFT+PC_AIRCRAFT_SEARCH_RANGE)=0x3000;
}

static void reused_slot(void) {
    ordinary();
    MEM32(SAVED_ID)=LIVE_ID;
    fc_guest_flightstep();
    check_destination(PLAYER+PC_ACTOR_X);
    assert(!draws && !MEM16(SEARCH) && MEM16(CHANGE)==ELAPSED);

    ordinary();
    fc_guest_flightstep();
    check_destination(GOAL);
    assert(!MEM32(TARGET) && MEM32(SAVED_ID)==OLD_ID);
    assert(MEM8(MOVEMENT)==FC_FLIGHT_RETURNING && MEM16(CHANGE)==1200);
    assert(homes==1 && draws==2 && !searches);
    printf("Reused slot, same low 16 bits -> home while old target is set, then clear, %u draws\n",draws);

    ordinary();
    MEM16(CHANGE)=ELAPSED-1;
    fc_guest_flightstep();
    check_destination(GOAL);
    assert(homes==2 && draws==5 && MEM16(CHANGE)==1152);
    assert(!MEM32(TARGET) && MEM32(SAVED_ID)==OLD_ID && MEM8(MOVEMENT)==FC_FLIGHT_RETURNING);
    printf("Movement also expires -> second home after clearing, %u draws, %u ticks\n",draws,MEM16(CHANGE));
}

static void search(void) {
    ordinary();
    MEM16(SEARCH)=ELAPSED-1;
    fc_guest_flightstep();
    check_destination(PLAYER+PC_ACTOR_X);
    assert(searches==1 && draws==1 && MEM32(TARGET)==PLAYER && MEM32(SAVED_ID)==LIVE_ID);

    ordinary();
    MEM16(SEARCH)=ELAPSED-1;
    MEM8(MOVEMENT)=FC_FLIGHT_RETURNING;
    fc_guest_flightstep();
    check_destination(GOAL);
    assert(searches==1 && draws==1 && MEM32(TARGET)==PLAYER && MEM32(SAVED_ID)==LIVE_ID);

    ordinary();
    MEM16(SEARCH)=ELAPSED-1;
    search_result=0;
    fc_guest_flightstep();
    check_destination(GOAL);
    assert(searches==1 && draws==1 && !MEM32(TARGET) && MEM32(SAVED_ID)==OLD_ID);
    assert(MEM8(MOVEMENT)==FC_FLIGHT_RETURNING && MEM16(CHANGE)==1200);
}

/* The player is one unit away. Two opposing Dreadnoughts tie at two
   units on opposite sides. Ten friendly turrets at home allow patrol.
   No friendly Dreadnought competes with the special order. */
static void add_actor(unsigned actor,unsigned kind,unsigned side,unsigned x,unsigned id) {
    MEM32(pc_actor_link_after(MEM32(PC_ACTOR_TAIL)))=actor;
    MEM32(PC_ACTOR_TAIL)=actor;
    MEM32(PC_ACTIVE_COUNT)++;
    MEM32(actor+PC_ACTOR_ID)=id;
    MEM8(actor+PC_ACTOR_CLASS)=kind;
    MEM8(actor+PC_ACTOR_TEAM)=side;
    MEM32(actor+PC_ACTOR_X)=x;
}
static void patrol(unsigned health,unsigned range,unsigned points) {
    setup(FC_CLASS_CAPTAIN);
    add_actor(AIRCRAFT,FC_CLASS_CAPTAIN,TEAM,0,1);
    add_actor(PLAYER,FC_CLASS_PLAYER,OPPONENT,0x10000,LIVE_ID);
    add_actor(DREADNOUGHT,FC_CLASS_SQUAD,OPPONENT,0x20000,0x40000003);
    add_actor(SECOND,FC_CLASS_SQUAD,OPPONENT,0u-0x20000,0x40000004);
    for (unsigned i=0;i<10;i++) add_actor(TURRETS+0x200*i,FC_CLASS_TURRET,TEAM,0x140000,5+i);
    MEM32(PC_PLAYER_ACTORS)=PLAYER;
    MEM32(PLAYER+PC_ACTOR_PLAYER)=PLAYER_STATE;
    MEM16(PLAYER+PC_ACTOR_HEALTH)=health;
    MEM16(PLAYER+PC_ACTOR_MAX_HEALTH)=100;
    MEM32(PC_CAPTAIN_ACTOR)=AIRCRAFT;
    MEM32(AIRCRAFT+PC_ACTOR_CAPTAIN_STATE)=CAPTAIN;
    MEM16(AIRCRAFT+PC_ACTOR_HEALTH)=100;
    MEM16(CAPTAIN+PC_CAPTAIN_THRESHOLD)=50;
    MEM32(CAPTAIN+PC_CAPTAIN_HOME)=0x140000;
    MEM8(CAPTAIN+PC_CAPTAIN_MODE)=FC_SKY_PATROL;
    MEM8(CAPTAIN+PC_CAPTAIN_OTHER)=OPPONENT;
    MEM32(GUN+PC_CADENCE_CONFIG)=1;
    MEM8(GUN+PC_CADENCE_FIELD)=4;
    MEM16(GUN+PC_CADENCE_RANGE)=range;
    MEM32(PC_MISSION_CLOCK)=123;
    MEM32(SESSION+PC_SESSION_LEVEL)=9;
    MEM32(SESSION+PC_SESSION_CPU_AIR)=10;
    MEM32(SESSION+PC_SESSION_CPU_POINTS)=points;
}

/* Trigger a real scan only when the strategy countdown goes negative.
   The two exact fixed-point lengths suffice for this roster. */
void FC_ENTRY(fc_guest_strategy)(void) {
    assert(!decisions && !services && draws==1 && MEM32(g_esp+4)==AIRCRAFT);
    assert(MEM16(CAPTAIN+PC_CAPTAIN_COUNTDOWN)==129);
    ++decisions;
    fc_guest_strategy();
}
void FC_ENTRY(fc_guest_sqrt_q16)(void) {
    uint32_t squared=MEM32(g_esp+4);
    assert(squared==0x10000 || squared==0x40000);
    g_eax=squared==0x10000?0x10000:0x20000;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_set_sky_captain_goal)(void) { fc_guest_set_sky_captain_goal(); }
void FC_ENTRY(fc_guest_weapon_target)(void) { fc_guest_weapon_target(); }
void FC_ENTRY(fc_guest_move_target)(void) { fc_guest_move_target(); }

/* Both extra weapons run before shared flight. The embedded gun runs
   after travel. All three must see the selected aim and its full ID. */
static uint32_t expected_aim;
void FC_ENTRY(fc_guest_cadenceupdate)(void) {
    static const uint32_t order[]={CAPTAIN+PC_CAPTAIN_FIRST_WEAPON,CAPTAIN+PC_CAPTAIN_SECOND_WEAPON,GUN};
    uint32_t controller=MEM32(g_esp+4);
    assert(services<3 && controller==order[services] && vectors==(services==2));
    assert(MEM32(g_esp+8)==ELAPSED && MEM32(g_esp+12)==AIRCRAFT);
    assert(!MEM32(g_esp+16) && MEM32(g_esp+20)==1);
    assert(MEM32(controller+PC_CADENCE_TARGET)==expected_aim);
    if (expected_aim) assert(MEM32(controller+PC_CADENCE_TARGET_ID)==MEM32(expected_aim+PC_ACTOR_ID));
    ++services;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_flightstep)(void) {
    assert(services==2 && MEM32(g_esp+4)==FC_ACTOR_TICK_METHOD);
    assert(MEM32(g_esp+8)==AIRCRAFT && MEM32(g_esp+12)==ELAPSED);
    fc_guest_flightstep();
}

static void captain_tick(uint32_t course,uint32_t aim,unsigned event) {
    expected_aim=aim;
    fc_guest_recovery();
    check_destination(course?course+PC_ACTOR_X:GOAL);
    assert(services==3 && !searches && !homes && !MEM16(SEARCH) && !MEM16(CHANGE));
    assert(MEM8(MOVEMENT)==FC_FLIGHT_NORMAL && MEM8(CAPTAIN+PC_CAPTAIN_MODE)==FC_SKY_PATROL);
    assert(MEM32(TARGET)==course && MEM32(SESSION+PC_SESSION_EVENT)==event);
    if (course) {
        assert(MEM32(SAVED_ID)==MEM32(course+PC_ACTOR_ID));
        assert(decisions==1 && draws==1);
    } else assert(!decisions && !draws && !MEM16(CAPTAIN+PC_CAPTAIN_COUNTDOWN));
}

static void pursuit(void) {
    patrol(24,0x1800,0);
    MEM16(CAPTAIN+PC_CAPTAIN_COUNTDOWN)=ELAPSED;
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
    for (unsigned i=0;i<4;i++) assert(MEM32(SESSION+PC_SESSION_OUTPOSTS+4*i)==(i<4-posts?0:TEAM));
    assert(MEM32(CAPTAIN+PC_CAPTAIN_CLAIM_CLOCK)==123);
    assert(MEM32(SESSION+PC_SESSION_CPU_POINTS)==balance);
    assert(MEM32(SESSION+PC_SESSION_SPECIAL_QUEUE)==ordered);
    assert(MEM32(PC_ACTIVE_COUNT)==14 && MEM32(PC_ACTOR_TAIL)==TURRETS+9*0x200);
    printf("%u points -> %u posts, %u left, %u Dreadnought orders, unchanged roster\n",
           points,posts,balance,ordered);
}

/* Zero speed, flat ground, no animation, and no model updates. */
void FC_ENTRY(fc_guest_flightheight)(void) { g_eax=0; g_esp+=4; }
void FC_ENTRY(fc_guest_normalize)(void) { g_esp+=4; }
void FC_ENTRY(fc_guest_capvector)(void) { g_esp+=4; }
void FC_ENTRY(fc_guest_smooth_vector_history)(void) { g_esp+=4; }
void FC_ENTRY(fc_guest_scale_xyz)(void) { g_esp+=4; }
void FC_ENTRY(fc_guest_forward_up)(void) { g_esp+=4; }
void FC_ENTRY(fc_guest_model_point)(void) {
    assert(MEM32(g_esp+4)==AIRCRAFT+PC_ACTOR_BASIS && MEM32(g_esp+8)==BOXES+8);
    ++poses;
    g_esp+=4;
}

/* Initialization, recovery turns and landing are outside this update. */
void FC_ENTRY(fc_guest_common_actor_method)(void) { abort(); }
void FC_ENTRY(fc_guest_recoveryturn)(void) { abort(); }
void FC_ENTRY(fc_guest_recoverycheck)(void) { abort(); }
void FC_ENTRY(fc_guest_frame_bounds)(void) { abort(); }
void FC_ENTRY(fc_guest_impactrequest)(void) { abort(); }
void FC_ENTRY(fc_guest_healthrefresh)(void) { abort(); }
void FC_ENTRY(fc_guest_clip_initialize)(void) { abort(); }
void FC_ENTRY(fc_guest_clip_step)(void) { abort(); }
void FC_ENTRY(fc_guest_sincos)(void) { abort(); }
void FC_ENTRY(fc_guest_find_actor_by_id)(void) { abort(); }
void FC_ENTRY(fc_guest_retireactor)(void) { abort(); }
void FC_ENTRY(fc_guest_forward)(void) { abort(); }
void FC_ENTRY(fc_guest_exponent)(void) { abort(); }
void FC_ENTRY(fc_guest_cadenceinit)(void) { abort(); }
void FC_ENTRY(fc_guest_floorquery)(void) { abort(); }
void FC_ENTRY(fc_guest_mission_expression)(void) { abort(); }
void FC_ENTRY(fc_guest_distance3)(void) { abort(); }
void FC_ENTRY(fc_guest_advance_coarse)(void) { abort(); }

int main(void) {
    reused_slot();
    search();
    pursuit();
    spending(100,3,10,0);
    spending(169,4,49,0);
    spending(170,4,0,1);
    return 0;
}
