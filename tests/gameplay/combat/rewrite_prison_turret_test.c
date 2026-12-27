/* A synthetic Crime War objective. Trace the same order through a region
   script, an owner with a mounted gun, its death and the mission clock.
   The programs, addresses, identities, times and scene are invented. */
#include "gameplay/weapons/actor_fire.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/missions/regions.h"
#include "gameplay/combat/actor_search.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/animation.h"
#include "platform/game_memory.h"
#include "rendering/models/native_packed.h"
#include "audio/game_audio.h"
#include "resources/game_stream.h"
#include "gameplay/scripts/rewrite_messages.h"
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
#include "gameplay/actors/native_hinge.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/actors/rewrite_hinge_frame.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/actors/rewrite_schedsvc.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/missions/native_spawns.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/missions/rewrite_spawns.h"
#include "gameplay/scripts/native_expression.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_schedule.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static _Alignas(uint32_t) uint8_t ram[0x520000];
enum {
    PLAYER=0x1000, OWNER=0x2000, GUN=0x3000, FIRE=GUN+PC_HINGE_WEAPON,
    CONFIG=0x4000, MODEL=0x4100, BOXES=0x4200, REGION=0x5000,
    REGISTRY=0x6000, ENTRY=0x6020, ORDER=0x6100, TEMPLATE=0x6200,
    RULES=0x7000, USERS=0x7100, WORLD=0x8000,
    ENABLE=0x20000, DEATH=0x20010, CHECK=0x20020, START=0x20030,
    ALLOW=0x20040, EMPTY=0x20050, NOTIFY=0x20060
};
enum { NUMBER=17, OWNER_ID=41, GUN_ID=42, OBJECTIVES=7, PLAYER_NUMBER=0x400d,
       CHECKS=8, STARTS=9 };
static unsigned crossings,created,part_ticks,searches,shots,deaths;

/* Anything outside this direct call chain is a test failure. */
uint32_t fc_stream_append(uint32_t key) { (void)key; abort(); }
uint32_t fc_stream_first(uint32_t key) { (void)key; abort(); }
int fc_stream_request(uint32_t key,uint32_t actor,int force) {
    (void)key; (void)actor; (void)force; abort();
}
uint32_t fc_create_part(uint32_t owner,uint32_t definition,unsigned index,
                        uint32_t model_slot,int squad) {
    (void)owner; (void)definition; (void)index; (void)model_slot; (void)squad; abort();
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    (void)instance; (void)frame; abort();
}
void fc_refresh_injury(uint32_t actor,int32_t previous) { (void)actor; (void)previous; abort(); }
uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    (void)state; (void)index; (void)request; (void)flags; abort();
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    (void)actor; (void)state; (void)elapsed; (void)selector; abort();
}
void fc_stop_actor_sound(int index) { (void)index; abort(); }
uint32_t fc_read_actor_attribute(uint32_t number,uint32_t field) { (void)number; (void)field; abort(); }
uint32_t fc_target_distance(uint32_t source,uint32_t target,uint32_t radius,uint32_t cutoff) {
    (void)source; (void)target; (void)radius; (void)cutoff;
    abort();
}
uint32_t fc_random_primary(void) { assert(0); return 0; }
void fc_transform_points(const volatile uint32_t matrix[9],const volatile uint32_t *points,
                         volatile uint32_t *out,uint32_t count) {
    (void)matrix; (void)points; (void)out; (void)count;
    abort();
}

/* The script engine handles the region command, both spawn callbacks
   and the retirement event. The target notification models
   a slot reused during the callback, keeping the low 16 bits of the ID. */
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
    if (complete) {
        if (program==DEATH) assert(fc_get_u32(OWNER+PC_ACTOR_ID)==OWNER_ID);
        return;
    }
    if (program==NOTIFY) {
        /* Target notifications use 14 bits. The region saw all 15. */
        assert(!event && initial==13 && owner==GUN);
        assert(searches==2 && !fc_get_u32(FIRE+PC_CADENCE_TARGET));
        fc_set_u32(PLAYER+PC_ACTOR_ID,0x10005);
        return;
    }
    if (program==ENABLE) {
        assert(!event && initial==PLAYER_NUMBER && !owner);
        ++crossings;
    } else if (program==DEATH) {
        assert(event==1 && initial==UINT32_MAX && owner==OWNER);
        assert(fc_get_u32(OWNER+PC_ACTOR_ID)==OWNER_ID);
        ++deaths;
    } else {
        assert(!event && initial==UINT32_MAX && !owner);
        switch (program) {
        case ALLOW: assert(!created && fc_get_u32(ENTRY+PC_ORDER_DESCRIPTOR)==ORDER); break;
        case EMPTY: assert(created==1); break;
        case CHECK: case START: break;
        default: abort();
        }
    }
}

void fc_test_spawn(FcSpawnSelection which,uint32_t selector,uint32_t entry,uint32_t method,uint32_t value) {
    assert(which==FC_LOOKUP_ID && selector==NUMBER && entry==ENTRY);
    assert(method==FC_SPAWN_SET_ENABLED && value==1);
}
/* Stand in for construction and model loading. Slot zero is empty. */
uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }
uint32_t fc_test_create_ordered(uint32_t request) {
    assert(request==ORDER+PC_ORDER_REQUEST);
    assert(fc_get_u32(ORDER+PC_ORDER_TEMPLATE)==TEMPLATE && fc_get_u32(TEMPLATE)==NUMBER);
    assert(!fc_get_u16(ORDER+PC_ORDER_REMAINING) && fc_get_u16(ORDER+PC_ORDER_LIVE)==1);
    ++created;
    fc_set_u32(OWNER+PC_ACTOR_ID,OWNER_ID);
    fc_set_u8(OWNER+PC_ACTOR_CLASS,FC_CLASS_SQUAD);
    fc_set_u16(OWNER+PC_ACTOR_NUMBER,fc_get_u32(TEMPLATE));
    fc_set_u32(OWNER+PC_ACTOR_RETIRE_SCRIPT,DEATH);
    fc_set_u8(OWNER+PC_SQUAD_PART_COUNT,2);
    fc_set_u32(OWNER+PC_ACTOR_PARTS+4,GUN);
    fc_set_u32(OWNER+PC_PARENT_FLAGS,FC_HINGE_PARENT_WORLD);
    fc_set_u32(GUN+PC_ACTOR_ID,GUN_ID);
    fc_set_u8(GUN+PC_ACTOR_CLASS,FC_CLASS_COMPOUND_PART);
    fc_set_u16(GUN+PC_ACTOR_NUMBER,fc_get_u16(OWNER+PC_ACTOR_NUMBER));
    fc_set_u32(GUN+PC_HINGE_PARENT,OWNER);
    fc_set_u16(GUN+PC_HINGE_FLAGS,FC_HINGE_FIXED_YAW);
    fc_set_u16(GUN+PC_HINGE_HOME,123);
    fc_set_u8(GUN+PC_HINGE_SOCKET,1);
    fc_set_u32(GUN+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u32(GUN+PC_CADENCE_SCRIPT,NOTIFY);
    fc_set_u32(PC_CADENCE_CAPACITY,10);
    fc_set_u32(FIRE+PC_CADENCE_CONFIG,CONFIG);
    fc_set_u8(CONFIG+PC_FIRE_ACTION,1);
    fc_set_u16(FIRE+PC_CADENCE_CHARGES,1);
    fc_set_u16(FIRE+PC_CADENCE_SHOTS,1);
    fc_set_u8(FIRE+PC_CADENCE_FIELD,1);
    fc_set_u8(FIRE+PC_CADENCE_SCAN_MODE,1);
    fc_set_u16(FIRE+PC_CADENCE_VALUE,1);
    fc_set_u16(FIRE+PC_CADENCE_RANGE,5);
    fc_set_u32(FIRE+PC_CADENCE_ACQUIRE,(uint32_t)-65536);
    fc_set_u16(FIRE+PC_CADENCE_PERIOD,4);
    return OWNER_ID;
}

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    assert(target==FC_ACTOR_ANIMATED);
    assert(message.method==FC_ACTOR_TICK_METHOD && message.actor==OWNER);
    return 0;
}
void fc_model_socket(uint32_t instance,uint32_t slot,void *out) {
    assert(fc_get_u32(GUN+PC_HINGE_PARENT)==OWNER);
    assert(fc_get_u16(GUN+PC_ACTOR_NUMBER)==NUMBER && fc_get_u32(GUN+PC_ACTOR_ID)==GUN_ID);
    ++part_ticks;
    assert(instance==OWNER+PC_ACTOR_MODEL && slot==1 && out==fc_game_pointer(GUN+PC_ACTOR_X));
}
void fc_sincos(uint32_t phase,const volatile uint16_t *quarter,
               volatile uint32_t *sine,volatile uint32_t *cosine) {
    (void)phase; (void)quarter; (void)sine; (void)cosine;
    abort();
}
uint32_t fc_heading(uint32_t z,uint32_t x,const volatile uint32_t *knots) {
    (void)z; (void)x; (void)knots;
    abort();
}
void fc_rotate_axes(volatile uint32_t basis[9],FcRotationSpace space,
                    uint32_t yaw,uint32_t pitch,uint32_t roll,
                    const volatile uint16_t *quarter) {
    assert(space==FC_WORLD_ROTATION && quarter && quarter==pc_quarter_wave());
    assert(yaw==123 && !pitch && !roll && basis==fc_game_pointer(GUN+PC_ACTOR_BASIS));
}
void fc_model_point(const void *pose,const void *point,void *out) { /* Model bounds. */
    assert(pose==fc_game_pointer(GUN+PC_ACTOR_BASIS));
    (void)point;
    assert(out==fc_game_pointer(GUN+PC_ACTOR_BOUND_CENTER));
}
uint32_t fc_find_target(uint32_t source,FcTargetQuery query) { /* First search finds nobody. */
    assert(fc_get_u16(GUN+PC_HINGE_YAW)==123);
    assert(source==GUN && query.field==1 && query.value==1 && query.mode==1);
    assert(query.range==80 && query.cutoff==(uint32_t)-65536 && !(uint8_t)query.prefer_priority);
    assert(fc_get_u16(FIRE+PC_CADENCE_COUNTDOWN)==4);
    return ++searches==1?0:PLAYER;
}
uint8_t fc_fire_actor_weapon(uint32_t weapon,uint32_t actor,uint32_t parent,uint8_t commit) { /* Stop at projectile dispatch. */
    assert(weapon==FIRE && actor==GUN && parent==OWNER && commit==1);
    assert(fc_get_u32(FIRE+PC_CADENCE_TARGET)==PLAYER && fc_get_u32(FIRE+PC_CADENCE_TARGET_ID)==0x10005);
    ++shots;
    return 1;
}

static void enter_region(void) {
    fc_set_u8(PLAYER+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u16(PLAYER+PC_ACTOR_NUMBER,PLAYER_NUMBER);
    fc_set_u32(PLAYER+PC_ACTOR_ID,5);
    fc_set_u16(REGION+PC_REGION_HALF_X,2);
    fc_set_u16(REGION+PC_REGION_HALF_Y,2);
    fc_set_u16(REGION+PC_REGION_HALF_Z,2);
    fc_set_u32(REGION+PC_REGION_SCRIPT,ENABLE);
    fc_set_u32(PC_ORDER_TABLE,REGISTRY);
    fc_set_u32(REGISTRY,1);
    fc_set_u32(REGISTRY+4,ENTRY);
    fc_set_u32(ENTRY+PC_ORDER_DESCRIPTOR,ORDER);
    fc_set_u32(ORDER+PC_ORDER_TEMPLATE,TEMPLATE);
    fc_set_u32(TEMPLATE,NUMBER);
    fc_set_u16(ORDER+PC_ORDER_PERIOD,10);
    fc_set_u16(ORDER+PC_ORDER_LIMIT,1);
    fc_set_u16(ORDER+PC_ORDER_FLAGS,1);
    fc_set_u16(ORDER+PC_ORDER_REMAINING,1);
    fc_set_u16(ORDER+PC_ORDER_TIME,99);
    fc_set_u32(ORDER+PC_ORDER_CONDITION,ALLOW);
    fc_set_u32(ORDER+PC_ORDER_ACTION,EMPTY);
    fc_set_u32(PLAYER+PC_ACTOR_X,32);
    int consumed=fc_region_contact(REGION,PLAYER);
    assert(!crossings && fc_get_u16(ORDER+PC_ORDER_FLAGS)==1 && !consumed);
    fc_set_u32(PLAYER+PC_ACTOR_X,31);
    consumed=fc_region_contact(REGION,PLAYER);
    assert(crossings==1 && !fc_get_u16(ORDER+PC_ORDER_FLAGS) && consumed==1);
    assert(!fc_get_u16(ORDER+PC_ORDER_TIME));
    fc_service_spawns(0);
    assert(!created);
    fc_service_spawns(1);
    assert(created==1 && fc_get_u16(ORDER+PC_ORDER_TIME)==9);
    puts("At the boundary the order stays disabled. Inside, the script enables it.");
    printf("Order %u created owner %u with gun %u in slot 1.\n",
           (unsigned)fc_get_u16(OWNER+PC_ACTOR_NUMBER),fc_get_u32(OWNER+PC_ACTOR_ID),fc_get_u32(GUN+PC_ACTOR_ID));
}

static void tick_owner(unsigned elapsed) {
    FcActorMessage tick=fc_actor_message(FC_ACTOR_TICK_METHOD,OWNER,elapsed,0);
    assert(fc_multi_part_owner_method(tick)==0);
    assert(fc_get_u16(GUN+PC_HINGE_YAW)==123);
    printf("Gun at yaw %u, search timer %d, searches %u, dispatches %u\n",
           (unsigned)fc_get_u16(GUN+PC_HINGE_YAW),(int16_t)fc_get_u16(FIRE+PC_CADENCE_COUNTDOWN),
           searches,shots);
}

static void last_objective(void) {
    fc_set_u32(PC_RULE_COUNT,1);
    fc_set_u32(PC_RULE_TABLE,RULES);
    fc_set_u32(pc_rule_field(RULES,0,FC_USES),1);
    fc_set_u32(pc_rule_field(RULES,0,FC_PERIOD),4);
    fc_set_u32(pc_rule_field(RULES,0,FC_COUNTDOWN),1);
    fc_set_u32(pc_rule_field(RULES,0,FC_CONDITION),CHECK);
    fc_set_u32(pc_rule_field(RULES,0,FC_ACTION_PROGRAM),START);
    fc_set_u32(PC_SCRIPT_USERS,USERS);
    fc_set_u32(USERS+4*OBJECTIVES,2);
    fc_set_u32(WORLD+PC_SESSION_REFERENCES+2*4,PC_MISSION_COUNTDOWN);
    fc_update_mission_schedule(2);
    assert(fc_get_u32(USERS+4*CHECKS)==1 && !fc_get_u32(USERS+4*STARTS));
    assert(fc_get_u32(pc_rule_field(RULES,0,FC_COUNTDOWN))==3);
    fc_retire_actor(OWNER);
    assert(!fc_get_u32(OWNER+PC_ACTOR_ID) && deaths==1);
    fc_retire_actor(OWNER);
    assert(deaths==1 && fc_get_u32(USERS+4*OBJECTIVES)==3);
    fc_update_mission_schedule(3);
    assert(!fc_get_u32(pc_rule_field(RULES,0,FC_COUNTDOWN)));
    assert(fc_get_u32(USERS+4*CHECKS)==1 && !fc_get_u32(USERS+4*STARTS));
    assert(!fc_get_u32(PC_MISSION_COUNTDOWN));
    fc_update_mission_schedule(1);
    assert(fc_get_u32(USERS+4*CHECKS)==2 && fc_get_u32(USERS+4*STARTS)==1);
    assert(fc_get_u32(PC_MISSION_COUNTDOWN)==19);
    assert(!fc_get_u32(pc_rule_field(RULES,0,FC_USES)));
    puts("The owner's death counts once. The rule waits at zero, then starts a 19-tick delay.");
}

int main(void) {
    for (unsigned i=0;i<sizeof ram/65536;i++)
        fc_record_pages[i]=(FcRecordPage){ram+i*65536,sizeof ram-i*65536};
    fc_set_u32(PC_SESSION,WORLD);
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
    assert(searches==1 && !shots && fc_get_u8(FIRE+PC_CADENCE_PENDING));
    tick_owner(4);
    assert(searches==1 && !shots && !fc_get_u16(FIRE+PC_CADENCE_COUNTDOWN));
    tick_owner(1);
    assert(part_ticks==3 && searches==2 && shots==1);
    last_objective();
    return 0;
}
