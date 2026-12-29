/* Patrol policy works on the current route and the weapon's distinct
   target record. A delayed hit may already name a new generation. */
#include <assert.h>
#include "gameplay/actors/actor_callbacks.h"
#include "wreckage_queries.h"
#include "gameplay/actors/force_release.h"
#include "gameplay/actors/rewrite_patrol_layout.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/player/vitals.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "rendering/effects/actor_effects.h"
#include "route_queries.h"
#include "gameplay/combat/cadence.h"
#include "actor_fire.h"
#include "gameplay/weapons/impact.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/animation.h"

enum { ACTOR=0x10000,OTHER=0x10200,PREVIOUS=0x10400,REQUEST=0x10600,DEF=0x10700,
       GRAPH=0x10800,CONFIG=0x10a00,ROOTS=0x11000 };
static uint8_t arena[65536],world[65536],angles[65536],roster[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x50]={roster,sizeof roster},
    [0x4a]={world,sizeof world},[0x48]={angles,sizeof angles}
};
static unsigned events,probes,commits,fired,bounds,moves,ended,effects;
static FcFieldRelease *active_release;
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage m) {
    assert(target==FC_ACTOR_ANIMATED);
    assert(m.method==2 && m.actor==ACTOR);
    fc_set_u32(m.argument+8,DEF);
    return 0;
}
uint32_t fc_common_actor_method(FcActorMessage m) { assert(m.actor==ACTOR); return 12; }
uint8_t fc_draw_actor(uint32_t actor,uint8_t groups) { assert(actor==ACTOR); return groups; }
static void unexpected_impact(uint32_t part,uint32_t code) { (void)part; (void)code; assert(0); }
void fc_start_impact_effect(uint32_t actor) { (void)actor; assert(0); }
void fc_refresh_injury(uint32_t actor,int32_t health) { (void)actor; (void)health; assert(0); }
uint32_t fc_run_expression(uint32_t program,uint32_t phase,uint32_t value,uint32_t actor) {
    (void)program; (void)phase; (void)value; (void)actor;
    assert(0);
    return 0;
}
void fc_stop_actor_sound(int sound) { (void)sound; assert(0); }
static uint32_t update_route(uint32_t route,uint32_t elapsed,uint32_t actor) {
    assert(route==ACTOR+220);
    assert(actor==ACTOR && elapsed==11 && bounds>moves);
    ++moves;
    return 0;
}

uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    assert(state==ACTOR+200 && request==1);
    if (flags && index==3) assert(fc_get_u8(ACTOR+350)==3);
    else if (flags) assert(index==256 && fc_get_u8(ACTOR+354)==2);
    else assert(!index);
    return 0;
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    assert(actor==ACTOR && state==ACTOR+200 && !selector);
    /* A nested update can change Z before patrol publishes X. */
    if (active_release) active_release->z=FC_RELEASE_STEP;
    if (fc_get_u8(actor+350)==fc_get_u8(actor+359)) assert(elapsed==231);
    return events;
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    assert(instance==ACTOR+40 && frame==UINT32_MAX);
    ++bounds;
}
uint8_t fc_update_cadence(uint32_t weapon,uint32_t elapsed,uint32_t actor,uint32_t parent,uint32_t commit) {
    assert(weapon==ACTOR+160 && elapsed==11 && actor==ACTOR && !parent);
    if (commit) ++commits;
    else {
        fc_set_u8(ACTOR+356,255);
        ++probes;
    }
    return 1;
}
uint8_t fc_fire_actor_weapon(uint32_t weapon,uint32_t actor,uint32_t parent,uint8_t commit) {
    assert(weapon==ACTOR+160 && actor==ACTOR && parent==ACTOR && commit && fc_get_u8(ACTOR+354)==1);
    ++fired;
    return 1;
}

uint32_t fc_request_effect(uint32_t actor,uint32_t code,const void *placement,uint32_t bank,uint32_t handler) {
    assert(actor==ACTOR && code==91 && !bank && !handler);
    if (placement) {
        assert(fc_get_u8(actor+32)==42 && ((const uint8_t *)placement)[73]==2);
        assert(((const uint32_t *)placement)[16]==50);
    } else assert(!fc_get_u8(actor+32));
    ++effects;
    return 0;
}
uint32_t fc_end_actor(uint32_t actor,uint8_t retire,uint8_t emit) {
    assert(actor==ACTOR && retire && emit);
    if (effects) assert(!fc_get_u8(actor+32));
    ++ended;
    return 1;
}
static void reset(void) {
    memset(arena,0,sizeof arena);
    fc_set_u32(PC_ACTOR_HEAD,0);
    fc_set_u32(PC_NORM_TABLE,ROOTS);
    fc_set_u32(ACTOR+160,CONFIG);
    fc_set_u16(ACTOR+192,7);
    fc_set_u32(ACTOR+220,GRAPH);
    fc_set_u16(ACTOR+212,0xffff);
    fc_set_u16(ACTOR+28,7);
    fc_set_u16(ACTOR+30,30);
    fc_set_u16(ACTOR+344,40);
    fc_set_u8(ACTOR+32,42);
    fc_set_u8(OTHER+24,1);
    fc_set_u32(OTHER+8,0x10007);
    fc_set_u16(OTHER+20,0xc007);
}
static uint32_t send(unsigned method) {
    return fc_patrol_actor_method(fc_actor_message(method,ACTOR,method==2?REQUEST:11,0));
}
static void initialize(void) {
    reset();
    fc_set_u16(ACTOR+170,20);
    fc_set_u16(ACTOR+268,45);
    fc_set_u16(ACTOR+270,36);
    fc_set_u8(DEF+73,4);
    fc_random_seed(17);
    uint32_t draw=fc_random_primary();
    FcRandomState expected=fc_random_snapshot();
    fc_random_seed(17);
    send(2);
    FcRandomState actual=fc_random_snapshot();
    assert(!memcmp(&actual,&expected,sizeof actual));
    assert(fc_get_u16(ACTOR+346)==20-draw%10);
    assert(fc_get_u16(ACTOR+344)==45 && fc_get_u16(ACTOR+268)==11 && fc_get_u16(ACTOR+270)==11);
    assert(send(3)==5 && send(16)==5);
}
static void retreat(void) {
    reset();
    FcDamagePacket packet={.source=OTHER};
    fc_set_u16(ACTOR+28,3);
    fc_set_u32(ACTOR+184,PREVIOUS);
    assert(fc_patrol_actor_method(fc_packet_message(ACTOR,&packet))==12);
    assert(fc_get_u8(ACTOR+351)==2 && fc_get_u16(ACTOR+286)==0x4007);
    assert(fc_get_u32(ACTOR+312)==OTHER && fc_get_u32(ACTOR+316)==0x10007);
    assert(fc_get_u32(ACTOR+184)==PREVIOUS);
    fc_set_u16(GRAPH+2,3);
    for (unsigned i=1;i<=2;i++) {
        uint32_t node=GRAPH+4+12*i;
        fc_set_u8(node,1);
        fc_set_u16(node+6,i==1?10:-10);
    }
    send(6);
    assert(fc_get_u8(ACTOR+351)==6 && fc_get_u16(ACTOR+286)==2);
    fc_set_u16(ACTOR+292,2);
    fc_set_u16(CONFIG+4,26);
    send(6);
    assert(fc_get_u8(ACTOR+351)==0 && fc_get_u16(ACTOR+28)==30 && fc_get_u16(ACTOR+192)==26);
    assert(moves==2 && commits==2);
}
static void animation(void) {
    reset();
    events=(2u<<7)|2;
    send(6);
    assert(fired==1 && !probes && commits==2);
    events=2;
    send(6);
    assert(fired==1 && probes==1 && commits==2);
    events=7;
    send(6);
    assert(ended==1 && bounds==4 && moves==4);
}
static void death(void) {
    reset();
    fc_set_u32(PC_ACTOR_HEAD,OTHER);
    fc_set_u32(OTHER+8,7);
    fc_set_u32(ACTOR+140,7);
    fc_set_u8(OTHER+22,18);
    send(4);
    assert(effects==1 && ended==2);
    reset();
    fc_set_u16(ACTOR+28,-120);
    send(4);
    assert(effects==2 && ended==3);
}
static void patrol_order(int has_target,int new_clip,enum FcReleaseLimit limit) {
    reset();
    events=0;
    fc_set_u8(ACTOR+PC_PATROL_MODE,has_target?0:1);
    /* Put the target beyond stopping range and allow the last policy
       decision to choose whether the patrol should pursue it. */
    if (has_target) {
        fc_set_u32(ACTOR+PC_PATROL_CADENCE+PC_CADENCE_TARGET,OTHER);
        fc_set_u32(ACTOR+PC_PATROL_CADENCE+PC_CADENCE_TARGET_ID,fc_get_u32(OTHER+PC_ACTOR_ID));
        fc_set_u32(OTHER+PC_ACTOR_BOUND_CENTER,0x10000);
    }
    fc_set_u8(ACTOR+PC_PATROL_SLOW_CLIP,new_clip?3:0);
    FcFieldRelease pass={0};
    FcActorMessage message=fc_actor_message(FC_ACTOR_TICK_METHOD,ACTOR,11,0);
    pass.z=FC_RELEASE_STOP;
    message.field_release=&pass;
    active_release=&pass;
    assert(!fc_patrol_actor_method(message));
    assert(fc_get_u8(ACTOR+PC_PATROL_MODE)==has_target);
    assert(fc_get_u8(ACTOR+PC_PATROL_REQUESTED_CLIP)==(new_clip?3:0));
    active_release=NULL;
    assert(pass.x==limit && pass.z==FC_RELEASE_STEP);
}
int main(void) {
    fc_test_routes((FcRouteHooks){ .update=update_route });
    fc_trace_wreckage(NULL,unexpected_impact);
    initialize();
    retreat();
    animation();
    death();
    patrol_order(1,0,FC_RELEASE_ONE);
    patrol_order(1,1,FC_RELEASE_FREE);
    patrol_order(0,0,FC_RELEASE_STOP);
    patrol_order(0,1,FC_RELEASE_FREE);
    return 0;
}
