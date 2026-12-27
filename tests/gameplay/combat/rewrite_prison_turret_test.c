/* A synthetic Crime War objective. Trace the same order through a region
   script, an owner with a mounted gun, its death and the mission clock.
   The programs, addresses, identities, times and scene are invented. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/native_hinge.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/actors/rewrite_actorsvc.h"
#include "gameplay/actors/rewrite_hinge.h"
#include "gameplay/actors/rewrite_hinge_frame.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/actors/rewrite_schedsvc.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/combat/rewrite_combat.h"
#include "gameplay/missions/native_spawns.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/missions/rewrite_spawns.h"
#include "gameplay/scripts/native_expression.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_schedule.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"

uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_cur_func;
ptrdiff_t g_mem_base;
static _Alignas(uint32_t) uint8_t ram[0x520000];
enum {
    PLAYER=0x1000, OWNER=0x2000, GUN=0x3000, FIRE=GUN+PC_HINGE_WEAPON,
    CONFIG=0x4000, MODEL=0x4100, BOXES=0x4200, REGION=0x5000,
    REGISTRY=0x6000, ENTRY=0x6020, ORDER=0x6100, TEMPLATE=0x6200,
    RULES=0x7000, USERS=0x7100, WORLD=0x8000, STACK=0x10000,
    ENABLE=0x20000, DEATH=0x20010, CHECK=0x20020, START=0x20030,
    ALLOW=0x20040, EMPTY=0x20050, NOTIFY=0x20060
};
enum { NUMBER=17, OWNER_ID=41, GUN_ID=42, OBJECTIVES=7, PLAYER_NUMBER=0x400d,
       CHECKS=8, STARTS=9 };
static unsigned crossings,created,part_ticks,searches,shots,deaths;

/* Anything outside this direct call chain is a test failure. */
recomp_func_t recomp_lookup(uint32_t va) { (void)va; abort(); }
recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; abort(); }
recomp_func_t recomp_lookup_import(uint32_t va) { (void)va; abort(); }
#define UNREACHED(child) void child(void) { assert(0); }
UNREACHED(FC_ENTRY(fc_guest_streamappend))
UNREACHED(FC_ENTRY(fc_guest_streamfirst))
UNREACHED(FC_ENTRY(fc_guest_streamrequest))
UNREACHED(FC_ENTRY(fc_guest_common_actor_method))
UNREACHED(FC_ENTRY(fc_guest_squadinit))
UNREACHED(FC_ENTRY(fc_guest_frame_bounds))
UNREACHED(FC_ENTRY(fc_guest_healthrefresh))
UNREACHED(FC_ENTRY(fc_guest_editprop))
UNREACHED(FC_ENTRY(fc_guest_clip_select))
UNREACHED(FC_ENTRY(fc_guest_clip_step))
UNREACHED(FC_ENTRY(fc_guest_channelstop))
UNREACHED(FC_ENTRY(fc_guest_sincos))
UNREACHED(FC_ENTRY(fc_guest_heading))
UNREACHED(FC_ENTRY(fc_guest_retireactor))
UNREACHED(FC_ENTRY(fc_guest_message_admit))
UNREACHED(FC_ENTRY(fc_guest_message_number))
UNREACHED(FC_ENTRY(fc_guest_message_group))
UNREACHED(FC_ENTRY(fc_guest_message_team))
UNREACHED(FC_ENTRY(fc_guest_findactor))
UNREACHED(FC_ENTRY(fc_guest_lock_range))
UNREACHED(FC_ENTRY(fc_guest_rng_draw_primary))
UNREACHED(FC_ENTRY(fc_guest_set_graph_node_flag))
UNREACHED(FC_ENTRY(fc_guest_cadencecommands))
UNREACHED(FC_ENTRY(fc_guest_spawn_group))
UNREACHED(FC_ENTRY(fc_guest_transform_many))

static uint32_t arg(unsigned n) { return MEM32(g_esp+4*n); }
static void run(void (*method)(void),uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    g_esp=STACK;
    MEM32(STACK)=RECOMP_RETADDR;
    MEM32(STACK+4)=a;
    MEM32(STACK+8)=b;
    MEM32(STACK+12)=c;
    MEM32(STACK+16)=d;
    method();
    assert(g_esp==STACK+4);
}

/* The script engine handles the region command, both spawn callbacks
   and the retirement event. The target notification models
   a slot reused during the callback, keeping the low 16 bits of the ID. */
void FC_ENTRY(fc_guest_mission_expression)(void) {
    uint32_t program=arg(1);
    if (program==NOTIFY) {
        /* Target notifications use 14 bits. The region saw all 15. */
        assert(!arg(2) && arg(3)==13 && arg(4)==GUN);
        assert(searches==2 && !MEM32(FIRE+PC_CADENCE_TARGET));
        MEM32(PLAYER+PC_ACTOR_ID)=0x10005;
        g_esp+=4;
        return;
    }
    if (program==ENABLE) {
        assert(!arg(2) && arg(3)==PLAYER_NUMBER && !arg(4));
        ++crossings;
    } else if (program==DEATH) {
        assert(arg(2)==1 && arg(3)==UINT32_MAX && arg(4)==OWNER);
        assert(MEM32(OWNER+PC_ACTOR_ID)==OWNER_ID);
        ++deaths;
    } else {
        assert(!arg(2) && arg(3)==UINT32_MAX && !arg(4));
        switch (program) {
        case ALLOW: assert(!created); break;
        case EMPTY: assert(created==1); break;
        default: abort();
        }
    }
    fc_guest_mission_expression();
    if (program==DEATH) assert(MEM32(OWNER+PC_ACTOR_ID)==OWNER_ID);
}

void FC_ENTRY(fc_guest_spawn_id)(void) {
    assert(arg(1)==NUMBER && arg(2)==FC_SPAWN_SET_ENABLED && arg(3)==1);
    fc_guest_spawn_id();
}
void FC_ENTRY(fc_guest_spawn_apply)(void) {
    assert(arg(1)==ENTRY && arg(2)==FC_SPAWN_SET_ENABLED && arg(3)==1);
    fc_guest_spawn_apply();
}
void FC_ENTRY(fc_guest_requestactor)(void) {
    assert(arg(1)==ENTRY && arg(2)==1);
    fc_guest_requestactor();
}

/* Stand in for construction and model loading. Slot zero is empty. */
void FC_ENTRY(fc_guest_createordered)(void) {
    assert(arg(1)==ORDER+PC_ORDER_REQUEST);
    assert(MEM32(ORDER+PC_ORDER_TEMPLATE)==TEMPLATE && MEM32(TEMPLATE)==NUMBER);
    assert(!MEM16(ORDER+PC_ORDER_REMAINING) && MEM16(ORDER+PC_ORDER_LIVE)==1);
    ++created;
    MEM32(OWNER+PC_ACTOR_ID)=OWNER_ID;
    MEM8(OWNER+PC_ACTOR_CLASS)=FC_CLASS_SQUAD;
    MEM16(OWNER+PC_ACTOR_NUMBER)=MEM32(TEMPLATE);
    MEM32(OWNER+PC_ACTOR_RETIRE_SCRIPT)=DEATH;
    MEM8(OWNER+PC_SQUAD_PART_COUNT)=2;
    MEM32(OWNER+PC_ACTOR_PARTS+4)=GUN;
    MEM32(OWNER+PC_PARENT_FLAGS)=FC_HINGE_PARENT_WORLD;
    MEM32(GUN+PC_ACTOR_ID)=GUN_ID;
    MEM8(GUN+PC_ACTOR_CLASS)=FC_CLASS_COMPOUND_PART;
    MEM16(GUN+PC_ACTOR_NUMBER)=MEM16(OWNER+PC_ACTOR_NUMBER);
    MEM32(GUN+PC_HINGE_PARENT)=OWNER;
    MEM16(GUN+PC_HINGE_FLAGS)=FC_HINGE_FIXED_YAW;
    MEM16(GUN+PC_HINGE_HOME)=123;
    MEM8(GUN+PC_HINGE_SOCKET)=1;
    MEM32(GUN+PC_ACTOR_MODEL)=MODEL;
    MEM32(MODEL+PC_MODEL_CONTACT_BOXES)=BOXES;
    MEM32(GUN+PC_CADENCE_SCRIPT)=NOTIFY;
    MEM32(PC_CADENCE_CAPACITY)=10;
    MEM32(FIRE+PC_CADENCE_CONFIG)=CONFIG;
    MEM8(CONFIG+PC_FIRE_ACTION)=1;
    MEM16(FIRE+PC_CADENCE_CHARGES)=1;
    MEM16(FIRE+PC_CADENCE_SHOTS)=1;
    MEM8(FIRE+PC_CADENCE_FIELD)=1;
    MEM8(FIRE+PC_CADENCE_SCAN_MODE)=1;
    MEM16(FIRE+PC_CADENCE_VALUE)=1;
    MEM16(FIRE+PC_CADENCE_RANGE)=5;
    MEM32(FIRE+PC_CADENCE_ACQUIRE)=(uint32_t)-65536;
    MEM16(FIRE+PC_CADENCE_PERIOD)=4;
    g_eax=OWNER_ID;
    g_esp+=4;
}

void FC_ENTRY(fc_guest_animated_actor_method)(void) { /* Common animation tick. */
    assert(arg(1)==FC_ACTOR_TICK_METHOD && arg(2)==OWNER);
    g_esp+=4;
}
void FC_ENTRY(fc_guest_hingestep)(void) {
    assert(arg(1)==GUN && MEM32(GUN+PC_HINGE_PARENT)==OWNER);
    assert(MEM16(GUN+PC_ACTOR_NUMBER)==NUMBER && MEM32(GUN+PC_ACTOR_ID)==GUN_ID);
    ++part_ticks;
    fc_guest_hingestep();
}
void FC_ENTRY(fc_guest_frame_socket)(void) { /* Parent socket. */
    assert(arg(1)==OWNER+PC_ACTOR_MODEL && arg(2)==1 && arg(3)==GUN+PC_ACTOR_X);
    g_esp+=4;
}
void FC_ENTRY(fc_guest_worldbasis)(void) { /* Fixed yaw. */
    assert(arg(1)==123 && arg(4)==GUN+PC_ACTOR_BASIS);
    g_esp+=4;
}
void FC_ENTRY(fc_guest_model_point)(void) { /* Model bounds. */
    assert(arg(1)==GUN+PC_ACTOR_BASIS && arg(3)==GUN+PC_ACTOR_BOUND_CENTER);
    g_esp+=4;
}
void FC_ENTRY(fc_guest_cadenceupdate)(void) {
    assert(arg(1)==FIRE && arg(3)==GUN && arg(4)==OWNER && (uint8_t)arg(5)==1);
    assert(MEM16(GUN+PC_HINGE_YAW)==123);
    fc_guest_cadenceupdate();
}
void FC_ENTRY(fc_guest_cadencetarget)(void) {
    assert(arg(1)==FIRE && arg(3)==GUN);
    fc_guest_cadencetarget();
}
void FC_ENTRY(fc_guest_selectactor)(void) { /* First search finds nobody. */
    assert(arg(1)==GUN && arg(2)==1 && arg(3)==1 && arg(4)==1);
    assert(arg(5)==80 && arg(6)==(uint32_t)-65536 && !(uint8_t)arg(7));
    assert(MEM16(FIRE+PC_CADENCE_COUNTDOWN)==4);
    g_eax=++searches==1?0:PLAYER;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_actordispatch)(void) { /* Stop at projectile dispatch. */
    assert(arg(1)==FIRE && arg(2)==GUN && arg(3)==OWNER && (uint8_t)arg(4)==1);
    assert(MEM32(FIRE+PC_CADENCE_TARGET)==PLAYER && MEM32(FIRE+PC_CADENCE_TARGET_ID)==0x10005);
    ++shots;
    g_eax=1;
    g_esp+=4;
}

static void enter_region(void) {
    MEM8(PLAYER+PC_ACTOR_CLASS)=FC_CLASS_PLAYER;
    MEM16(PLAYER+PC_ACTOR_NUMBER)=PLAYER_NUMBER;
    MEM32(PLAYER+PC_ACTOR_ID)=5;
    MEM16(REGION+PC_REGION_HALF_X)=2;
    MEM16(REGION+PC_REGION_HALF_Y)=2;
    MEM16(REGION+PC_REGION_HALF_Z)=2;
    MEM32(REGION+PC_REGION_SCRIPT)=ENABLE;
    MEM32(PC_ORDER_TABLE)=REGISTRY;
    MEM32(REGISTRY)=1;
    MEM32(REGISTRY+4)=ENTRY;
    MEM32(ENTRY+PC_ORDER_DESCRIPTOR)=ORDER;
    MEM32(ORDER+PC_ORDER_TEMPLATE)=TEMPLATE;
    MEM32(TEMPLATE)=NUMBER;
    MEM16(ORDER+PC_ORDER_PERIOD)=10;
    MEM16(ORDER+PC_ORDER_LIMIT)=1;
    MEM16(ORDER+PC_ORDER_FLAGS)=1;
    MEM16(ORDER+PC_ORDER_REMAINING)=1;
    MEM16(ORDER+PC_ORDER_TIME)=99;
    MEM32(ORDER+PC_ORDER_CONDITION)=ALLOW;
    MEM32(ORDER+PC_ORDER_ACTION)=EMPTY;
    MEM32(PLAYER+PC_ACTOR_X)=32;
    run(fc_guest_regioncontact,REGION,PLAYER,0,0);
    assert(!crossings && MEM16(ORDER+PC_ORDER_FLAGS)==1 && !(uint8_t)g_eax);
    MEM32(PLAYER+PC_ACTOR_X)=31;
    run(fc_guest_regioncontact,REGION,PLAYER,0,0);
    assert(crossings==1 && !MEM16(ORDER+PC_ORDER_FLAGS) && (uint8_t)g_eax==1);
    assert(!MEM16(ORDER+PC_ORDER_TIME));
    run(fc_guest_spawn_service,0,0,0,0);
    assert(!created);
    run(fc_guest_spawn_service,1,0,0,0);
    assert(created==1 && MEM16(ORDER+PC_ORDER_TIME)==9);
    puts("At the boundary the order stays disabled. Inside, the script enables it.");
    printf("Order %u created owner %u with gun %u in slot 1.\n",
           (unsigned)MEM16(OWNER+PC_ACTOR_NUMBER),MEM32(OWNER+PC_ACTOR_ID),MEM32(GUN+PC_ACTOR_ID));
}

static void tick_owner(unsigned elapsed) {
    run(fc_guest_multi_part_owner_method,FC_ACTOR_TICK_METHOD,OWNER,elapsed,0);
    printf("Gun at yaw %u, search timer %d, searches %u, dispatches %u\n",
           (unsigned)MEM16(GUN+PC_HINGE_YAW),(int16_t)MEM16(FIRE+PC_CADENCE_COUNTDOWN),
           searches,shots);
}

static void last_objective(void) {
    MEM32(PC_RULE_COUNT)=1;
    MEM32(PC_RULE_TABLE)=RULES;
    MEM32(pc_rule_field(RULES,0,FC_USES))=1;
    MEM32(pc_rule_field(RULES,0,FC_PERIOD))=4;
    MEM32(pc_rule_field(RULES,0,FC_COUNTDOWN))=1;
    MEM32(pc_rule_field(RULES,0,FC_CONDITION))=CHECK;
    MEM32(pc_rule_field(RULES,0,FC_ACTION_PROGRAM))=START;
    MEM32(PC_SCRIPT_USERS)=USERS;
    MEM32(USERS+4*OBJECTIVES)=2;
    MEM32(WORLD+PC_SESSION_REFERENCES+2*4)=PC_MISSION_COUNTDOWN;
    run(fc_guest_mission_schedule,2,0,0,0);
    assert(MEM32(USERS+4*CHECKS)==1 && !MEM32(USERS+4*STARTS));
    assert(MEM32(pc_rule_field(RULES,0,FC_COUNTDOWN))==3);
    run(fc_guest_retireactor,OWNER,0,0,0);
    assert(!MEM32(OWNER+PC_ACTOR_ID) && deaths==1);
    run(fc_guest_retireactor,OWNER,0,0,0);
    assert(deaths==1 && MEM32(USERS+4*OBJECTIVES)==3);
    run(fc_guest_mission_schedule,3,0,0,0);
    assert(!MEM32(pc_rule_field(RULES,0,FC_COUNTDOWN)));
    assert(MEM32(USERS+4*CHECKS)==1 && !MEM32(USERS+4*STARTS));
    assert(!MEM32(PC_MISSION_COUNTDOWN));
    run(fc_guest_mission_schedule,1,0,0,0);
    assert(MEM32(USERS+4*CHECKS)==2 && MEM32(USERS+4*STARTS)==1);
    assert(MEM32(PC_MISSION_COUNTDOWN)==19);
    assert(!MEM32(pc_rule_field(RULES,0,FC_USES)));
    puts("The owner's death counts once. The rule waits at zero, then starts a 19-tick delay.");
}

int main(void) {
    g_mem_base=(ptrdiff_t)ram;
    MEM32(PC_SESSION)=WORLD;
#define LITERAL(n) (0x80u+(n))
    const uint8_t enable[]={LITERAL(NUMBER),LITERAL(FC_SPAWN_SET_ENABLED),LITERAL(1),EX_SPAWN_ID,0};
    const uint8_t death[]={LITERAL(OBJECTIVES),EX_INC_USER,0};
    /* Count actual script executions in the mission's user bank. */
    const uint8_t check[]={LITERAL(CHECKS),EX_INC_USER,
                           LITERAL(OBJECTIVES),EX_READ_USER,LITERAL(2),EX_GREATER,0};
    const uint8_t start[]={LITERAL(STARTS),EX_INC_USER,LITERAL(19),LITERAL(2),EX_SET_REFERENCE,0};
    memcpy(ram+ENABLE,enable,sizeof enable);
    memcpy(ram+DEATH,death,sizeof death);
    memcpy(ram+CHECK,check,sizeof check);
    memcpy(ram+START,start,sizeof start);
    ram[ALLOW]=LITERAL(1);
    ram[NOTIFY]=1;
    enter_region();
    tick_owner(1);
    assert(searches==1 && !shots && MEM8(FIRE+PC_CADENCE_PENDING));
    tick_owner(4);
    assert(searches==1 && !shots && !MEM16(FIRE+PC_CADENCE_COUNTDOWN));
    tick_owner(1);
    assert(part_ticks==3 && searches==2 && shots==1);
    last_objective();
    return 0;
}
