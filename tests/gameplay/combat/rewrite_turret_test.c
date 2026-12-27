/* A stale target triggers a script just before a turret fires. Run the
   class method, pose, inbox and weapon updates. The script, projectile
   dispatcher and model calls below stand in for the rest of the game. */
#include "gameplay/weapons/actor_fire.h"
#include "gameplay/combat/actor_search.h"
#include "rendering/models/animation.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/ai/rewrite_travel.h"
#include "platform/game_memory.h"
#include "rendering/models/native_packed.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "math/native_rng.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "platform/records.h"
#include "gameplay/actors/native_linkstate.h"
#include <stdlib.h>
#include "gameplay/actors/actor_factory.h"
#include "gameplay/combat/cadence.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "gameplay/combat/native_cadence.h"
#include "gameplay/combat/native_combat.h"

/* The component and model fixtures share one page. */
static _Alignas(uint32_t) uint8_t ram[65536];
enum {
    TURRET=0x20000, FIRE=TURRET+PC_COMPONENT_CADENCE,
    OLD=0x21000, NEW=0x22000, MODEL=0x23000, CONFIG=0x24000,
    SCRIPT=0x25000, TABLE=0x26000
};
static unsigned commands,scripts,shots,angles,transforms,captures;
static int stale;

void fc_test_compact(uint32_t actor,unsigned index) {
    assert(actor==TURRET && index==0);
    if (!commands++) {
        assert(!(fc_get_u8(TURRET+PC_COMPONENT_FLAGS)&FC_POSE_INHIBITED));
        /* Model and weapon were absent on entry. The weapon's enable
           message becomes the first slot when the pose message goes. */
        fc_set_u32(TURRET+PC_ACTOR_MODEL,MODEL);
        fc_set_u32(FIRE+PC_CADENCE_CONFIG,CONFIG);
    } else {
        assert(commands==2 && !(fc_get_u16(FIRE+PC_CADENCE_FLAGS)&FC_CADENCE_DISABLED));
    }
}
/* The stale generation causes a loss script once the shot is ready.
   Install a new target and turn on tracking before the tick resumes. */
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    assert(program==SCRIPT && !event && !initial && owner==TURRET);
    assert(commands==2 && !scripts && !shots && !fc_get_u32(TURRET+PC_COMPONENT_TARGET));
    assert(fc_get_u8(FIRE+PC_CADENCE_PENDING) && !fc_get_u16(FIRE+PC_CADENCE_SHOTS));
    ++scripts;
    fc_set_u8(TURRET+PC_COMPONENT_FLAGS,FC_POSE_TRACKING|FC_POSE_USE_CADENCE);
    fc_set_u32(TURRET+PC_COMPONENT_TARGET,NEW);
    fc_set_u32(TURRET+PC_COMPONENT_TARGET_ID,stale?19:0x10013);
    return 0;
}
uint8_t fc_fire_actor_weapon(uint32_t weapon,uint32_t actor,uint32_t parent,uint8_t commit) {
    assert(scripts==1 && weapon==FIRE && actor==TURRET && !parent && commit==1);
    assert(fc_get_u32(FIRE+PC_CADENCE_TARGET)==NEW);
    assert(fc_get_u32(FIRE+PC_CADENCE_TARGET_ID)==(stale?19u:0x10013u));
    ++shots;
    return 1;
}
uint32_t fc_heading(uint32_t z,uint32_t x,const volatile uint32_t *knots) {
    assert(knots && knots==pc_bearing_knots());
    assert(shots==1 && !stale && z==300 && x==50);
    ++angles;
    return 40u<<12;
}
void fc_rotate_axes(volatile uint32_t basis[9],FcRotationSpace space,
                    uint32_t yaw,uint32_t pitch,uint32_t roll,
                    const volatile uint16_t *quarter) {
    assert(space==FC_WORLD_ROTATION && quarter && quarter==pc_quarter_wave());
    assert(angles==1 && yaw==fc_get_u16(TURRET+PC_COMPONENT_YAW));
    assert(!pitch && !roll && basis==fc_game_pointer(TURRET+PC_ACTOR_BASIS));
    fc_set_u32(TURRET+PC_COMPONENT_FORWARD,123);
}
void fc_model_point(const void *pose,const void *point,void *out) {
    ++transforms;
    assert(pose==fc_game_pointer(TURRET+PC_ACTOR_BASIS));
    assert(point==fc_game_pointer(pc_contact_boxes(TABLE,2)));
    assert(out==fc_game_pointer(TURRET+PC_ACTOR_BOUND_CENTER));
}
void fc_touch_capture_point(uint32_t actor,uint32_t entrant) {
    assert(actor==TURRET && entrant==NEW);
    ++captures;
    fc_set_u32(TURRET+PC_COMPONENT_LINK,NEW);
}

uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }
uint32_t fc_find_actor_by_id(uint32_t identity) { (void)identity; abort(); }
void fc_unregister_support(uint32_t actor) { (void)actor; abort(); }
uint32_t fc_find_target(uint32_t source,FcTargetQuery query) {
    (void)source; (void)query; abort();
}
uint32_t fc_vector_length(const volatile uint32_t point[3]) {
    (void)point;
    abort();
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    (void)actor; (void)state; (void)elapsed; (void)selector; abort();
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    (void)instance; (void)frame; abort();
}
uint32_t fc_random_primary(void) { assert(0); return 0; }
uint32_t fc_target_distance(uint32_t source,uint32_t target,uint32_t radius,uint32_t cutoff) {
    (void)source; (void)target; (void)radius; (void)cutoff;
    abort();
}
void fc_bind_model(uint32_t view,uint32_t model,uint32_t flags) {
    (void)view; (void)model; (void)flags; abort();
}

/* This test starts with an existing gun. Construction is covered separately. */
uint32_t fc_create_local_actor(const FcActorRequest *request) { (void)request; abort(); }
uint32_t fc_create_setup_actor(const FcActorSetup *setup) { (void)setup; abort(); }
uint32_t fc_create_actor(uint32_t request) { (void)request; abort(); }
uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    (void)point; (void)rank; abort();
}
void fc_model_socket(uint32_t instance,uint32_t slot,void *out) {
    (void)instance; (void)slot; (void)out; abort();
}
void fc_register_support(uint32_t actor,uint8_t material) { (void)actor; (void)material; abort(); }
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    (void)header; (void)state; (void)forward; (void)index; abort();
}
void fc_sincos(uint32_t phase,const volatile uint16_t *quarter,volatile uint32_t *s,volatile uint32_t *c) {
    (void)phase; (void)quarter; (void)s; (void)c; abort();
}

static uint32_t send_method(unsigned method,unsigned value) {
    uint32_t result=fc_aiming_component_method(fc_actor_message(method,TURRET,value,0));
    return result;
}
static void burst(unsigned elapsed,int reused) {
    memset(ram,0,sizeof ram);
    commands=scripts=shots=angles=transforms=captures=0;
    stale=reused;
    fc_set_u8(TURRET+PC_ACTOR_CLASS,FC_CLASS_TURRET);
    fc_set_u8(TURRET+PC_COMPONENT_FLAGS,FC_POSE_INHIBITED);
    fc_set_u16(TURRET+PC_COMPONENT_RATE,3);
    fc_set_u16(TURRET+PC_COMPONENT_FRAME,2);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,TABLE);
    fc_set_u32(TURRET+PC_ACTOR_BOUND_CENTER,20);
    fc_set_u32(TURRET+PC_ACTOR_BOUND_CENTER+8,100);
    fc_set_u32(NEW+PC_ACTOR_BOUND_CENTER,70);
    fc_set_u32(NEW+PC_ACTOR_BOUND_CENTER+8,400);
    fc_set_u32(NEW+PC_ACTOR_ID,0x10013);
    fc_set_u32(OLD+PC_ACTOR_ID,0x1000a);
    fc_set_u32(TURRET+PC_COMPONENT_TARGET,OLD);
    fc_set_u32(TURRET+PC_COMPONENT_TARGET_ID,10);
    fc_set_u32(TURRET+PC_CADENCE_SCRIPT,SCRIPT);
    fc_set_u8(SCRIPT,1);
    fc_set_u32(0x50e424,200);
    fc_set_u32(PC_ACTIVE_COUNT,190);
    fc_set_u16(FIRE+PC_CADENCE_CHARGES,1);
    fc_set_u8(FIRE+PC_CADENCE_FIELD,1);
    fc_set_u16(FIRE+PC_CADENCE_FLAGS,FC_CADENCE_DISABLED|FC_CADENCE_NOTIFY_LOSS);
    fc_set_u8(CONFIG+PC_FIRE_ACTION,1);
    fc_set_u16(CONFIG+PC_FIRE_REST_TICKS,601);
    fc_set_u16(CONFIG+PC_FIRE_BURST_SIZE,1);
    fc_set_u16(CONFIG+PC_FIRE_SHOT_TICKS,0);
    /* Missing model, then missing configuration, both suppress the weapon. */
    fc_set_u32(FIRE+PC_CADENCE_CONFIG,CONFIG);
    send_method(FC_ACTOR_TICK_METHOD,1);
    fc_set_u32(FIRE+PC_CADENCE_CONFIG,0);
    fc_set_u32(TURRET+PC_ACTOR_MODEL,MODEL);
    send_method(FC_ACTOR_TICK_METHOD,1);
    fc_set_u32(TURRET+PC_ACTOR_MODEL,0);
    assert(!commands && !scripts && !shots && !fc_get_u16(FIRE+PC_CADENCE_TICKS));

    fc_set_u8(pc_inbox_slot(TURRET,0),FC_POSE_ENABLE_COMMAND);
    fc_set_u8(pc_inbox_slot(TURRET,0)+PC_MESSAGE_ARGUMENT,1);
    fc_set_u8(pc_inbox_slot(TURRET,1),FC_CADENCE_FIRST_COMMAND);
    fc_set_u8(pc_inbox_slot(TURRET,1)+PC_MESSAGE_ARGUMENT,1);
    fc_set_u16(FIRE+PC_CADENCE_TICKS,592);
    /* With nine slots available the cadence must leave even an enable
       command in the inbox. The next update sees a newly freed slot. */
    fc_set_u32(FIRE+PC_CADENCE_CONFIG,CONFIG);
    fc_set_u32(PC_ACTIVE_COUNT,191);
    assert(!fc_update_cadence(FIRE,8,TURRET,0,1));
    assert(!commands && fc_get_u8(pc_inbox_slot(TURRET,1))==FC_CADENCE_FIRST_COMMAND);
    assert(fc_get_u16(FIRE+PC_CADENCE_TICKS)==592);
    fc_set_u32(FIRE+PC_CADENCE_CONFIG,0);
    fc_set_u32(PC_ACTIVE_COUNT,190);
    send_method(FC_ACTOR_TICK_METHOD,8);
    assert(commands==2 && !fc_get_u8(TURRET+PC_ACTOR_INBOX));
    assert(fc_get_u16(FIRE+PC_CADENCE_TICKS)==600 && !fc_get_u16(FIRE+PC_CADENCE_SHOTS));
    assert(!fc_get_u8(FIRE+PC_CADENCE_PENDING));
    send_method(FC_ACTOR_TICK_METHOD,1);
    assert(!fc_get_u16(FIRE+PC_CADENCE_TICKS) && fc_get_u16(FIRE+PC_CADENCE_SHOTS)==1);
    assert(!fc_get_u8(FIRE+PC_CADENCE_PENDING) && !scripts && !shots && !angles);
    if (!elapsed) puts("At 600 the turret waits. At 601 the burst refills without firing.");
    fc_wreckage_motion(73);
    send_method(FC_ACTOR_TICK_METHOD,elapsed);
    /* Only the live, moving gun rotates. */
    assert(fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==
           (reused||!elapsed?73:(uint8_t)(TURRET+PC_ACTOR_BASIS)));
    assert(scripts==1 && shots==1 && angles==!reused && transforms==!reused);
    assert(fc_get_u16(TURRET+PC_COMPONENT_YAW)==(reused?0:3*elapsed));
    assert(fc_get_u32(TURRET+PC_COMPONENT_DIRECTION)==(reused?0:123));
    printf("Next call, elapsed %u, callback target %s, aim requests %u, yaw %u\n",
           elapsed,reused?"stale":"live",angles,(unsigned)fc_get_u16(TURRET+PC_COMPONENT_YAW));
}
int main(void) {
    assert(fc_game_storage_begin());
    fc_record_pages[2]=(FcRecordPage){ram,sizeof ram};
    burst(0,0);
    burst(8,0);
    burst(8,1);
    assert(send_method(FC_ACTOR_QUERY_METHOD,NEW)==1 && !captures);
    fc_set_u8(TURRET+PC_ACTOR_CLASS,FC_CLASS_CAPTURE);
    assert(!send_method(FC_ACTOR_QUERY_METHOD,NEW) && captures==1);
    fc_game_storage_end();
    return 0;
}
