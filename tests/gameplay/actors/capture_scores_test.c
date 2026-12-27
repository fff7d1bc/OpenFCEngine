/* Capture and release award different sides of the same point. Exercise
   the component, contact rules and live roster together. */
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/aiming.h"
#include "gameplay/actors/platforms.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/rewrite_capture_layout.h"
#include "gameplay/ai/native_capture_policy.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/physics/floor.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "math/native_euler.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/model_draw.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* No model assembly, support registration or firing during contact. */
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
void fc_rotate_axes(volatile uint32_t basis[9],FcRotationSpace space,uint32_t yaw,
                    uint32_t pitch,uint32_t roll,const volatile uint16_t *quarter) {
    (void)basis; (void)space; (void)yaw; (void)pitch; (void)roll; (void)quarter; abort();
}
void fc_init_cadence(uint32_t config,uint32_t weapon) { (void)config; (void)weapon; abort(); }
void fc_place_aiming_center(uint32_t actor) { (void)actor; abort(); }
void fc_advance_aiming_component(uint32_t actor,uint32_t elapsed) {
    (void)actor; (void)elapsed; abort();
}

enum {
    POINT=0x20000, PAIR=0x20400, FIRST=0x20800, SECOND=0x20c00,
    PILOT_A=0x21000, PILOT_B=0x21400, CAPTAIN=0x21800, AI=0x21c00,
    MATCH=0x22000, SCRIPT=0x22400, PROXY=0x22800, SHOT=0x22c00,
    RED=5, BLUE=9, PLAYER_LOSSES=16, CAPTAIN_LOSSES=56
};
static uint8_t records[65536];
static unsigned scripts,unlinks,releases;
static int suppress;

static void start(unsigned players) {
    memset(records,0,sizeof records);
    assert(fc_game_storage_begin());
    fc_record_pages[2]=(FcRecordPage){records,sizeof records};
    scripts=unlinks=releases=0;
    suppress=0;
    fc_set_u32(PC_SESSION,MATCH);
    fc_set_u32(PC_PLAYER_COUNT,players);
    fc_set_u32(PC_PLAYER_ACTORS,FIRST);
    fc_set_u32(PC_PLAYER_ACTORS+4,players==2?SECOND:0);
    fc_set_u32(PC_CAPTAIN_ACTOR,players==1?CAPTAIN:0);
    fc_set_u8(FIRST+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u8(SECOND+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u8(FIRST+PC_ACTOR_TEAM,RED);
    fc_set_u8(SECOND+PC_ACTOR_TEAM,BLUE);
    fc_set_u16(FIRST+PC_ACTOR_NUMBER,0xc123);
    fc_set_u16(SECOND+PC_ACTOR_NUMBER,0x437);
    fc_set_u32(FIRST+PC_ACTOR_PLAYER,PILOT_A);
    fc_set_u32(SECOND+PC_ACTOR_PLAYER,PILOT_B);
    fc_set_u8(PILOT_B+PC_PLAYER_INDEX,1);
    fc_set_u8(CAPTAIN+PC_ACTOR_CLASS,FC_CLASS_CAPTAIN);
    fc_set_u8(CAPTAIN+PC_ACTOR_TEAM,BLUE);
    fc_set_u16(CAPTAIN+PC_ACTOR_NUMBER,110);
    fc_set_u32(CAPTAIN+PC_ACTOR_CAPTAIN_STATE,AI);
    fc_set_u16(AI+PC_CAPTAIN_COUNTDOWN,101);
    fc_set_u8(POINT+PC_ACTOR_CLASS,FC_CLASS_CAPTURE);
    fc_set_u32(POINT+PC_ACTOR_FLAGS,1|FC_CAPTURE_SCRIPT_FLAG);
    fc_set_u32(POINT+PC_CAPTURE_PAIR,PAIR);
    fc_set_u8(POINT+PC_CAPTURE_TEAMS,RED);
    fc_set_u8(POINT+PC_CAPTURE_TEAMS+1,BLUE);
    fc_set_u8(POINT+PC_CAPTURE_MARKER_STYLES,41);
    fc_set_u8(POINT+PC_CAPTURE_MARKER_STYLES+1,67);
    fc_set_u8(POINT+PC_ACTOR_U_SHIFT,250);
    fc_set_u8(POINT+PC_ACTOR_V_SHIFT,30);
    fc_set_u8(POINT+PC_CAPTURE_UV_STEPS,9);
    fc_set_u8(POINT+PC_CAPTURE_UV_STEPS+1,11);
    fc_set_u32(MATCH+PC_SESSION_POINTS,10);
    fc_set_u32(MATCH+PC_SESSION_POINTS+4,20);
    fc_set_u32(MATCH+PC_CAPTURE_TOTALS,31);
    fc_set_u32(MATCH+PC_CAPTURE_TOTALS+4,47);
    fc_set_u32(MATCH+PC_SESSION_EVENT,55);
}
static void finish(void) {
    fc_record_pages[2]=(FcRecordPage){0};
    fc_game_storage_end();
}
static void scores(unsigned a,unsigned b,unsigned event) {
    assert(fc_get_u32(MATCH+PC_SESSION_POINTS)==10+a);
    assert(fc_get_u32(MATCH+PC_SESSION_POINTS+4)==20+b);
    assert(fc_get_u32(MATCH+PC_CAPTURE_TOTALS)==31+a);
    assert(fc_get_u32(MATCH+PC_CAPTURE_TOTALS+4)==47+b);
    assert(fc_get_u32(MATCH+PC_SESSION_EVENT)==event);
}
static uint32_t touch(uint32_t entrant) {
    return fc_aiming_component_method(fc_actor_message(FC_ACTOR_QUERY_METHOD,POINT,entrant,0));
}
static void release(void) {
    assert(fc_aiming_component_method(fc_actor_message(FC_ACTOR_RELEASE_METHOD,POINT,0,0))==17);
    assert(releases==1);
}
uint32_t fc_common_actor_method(FcActorMessage message) {
    assert(message.actor==POINT && message.method==FC_ACTOR_RELEASE_METHOD);
    ++releases;
    return 17;
}
void fc_unregister_support(uint32_t actor) {
    assert(actor==POINT && !releases);
    ++unlinks;
    if (suppress) fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x4000000);
}
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    assert(program==SCRIPT && event==0 && initial==0x4123 && owner==POINT);
    assert(++scripts==1);
    scores(0,1,55);
    assert(fc_get_u16(PILOT_A+PC_PLAYER_CAPTURE_COUNT)==1);
    /* A second contact from the script cannot claim the point again. */
    assert(touch(SECOND));
    fc_set_u32(POINT+PC_COMPONENT_EXTRA,PROXY);
    return 0;
}

static void two_players(void) {
    start(2);
    /* Reverse the balance indices. The opponent is still selected by slot. */
    fc_set_u8(PILOT_A+PC_PLAYER_INDEX,1);
    fc_set_u8(PILOT_B+PC_PLAYER_INDEX,0);
    fc_set_u32(POINT+PC_CAPTURE_SCRIPT,SCRIPT);
    fc_set_u8(SCRIPT,1);
    fc_set_u8(PROXY+PC_ACTOR_CLASS,FC_CLASS_PLAYER_PROXY);
    fc_set_u8(PROXY+PC_ACTOR_TEAM,BLUE);
    fc_set_u32(PROXY+PC_PROXY_OWNER,FIRST);
    /* The proxy follows its owner's Use edge. A hold or release does
       not take the point. Keep the fixture independent of the layout. */
    enum { USE_EDGE=64 };
    for (unsigned edge=1;edge<=3;edge++) {
        fc_set_u32(PILOT_A+USE_EDGE,edge);
        assert(touch(PROXY));
        scores(0,0,55);
        assert(!scripts && !fc_get_u8(POINT+PC_CAPTURE_SIDE));
    }
    fc_set_u32(PILOT_A+USE_EDGE,0);
    assert(!touch(PROXY)); /* The script made the proxy a linked part. */
    assert(scripts==1 && touch(SECOND));
    assert(fc_get_u8(POINT+PC_ACTOR_TEAM)==RED && fc_get_u8(PAIR+PC_ACTOR_TEAM)==RED);
    assert(fc_get_u8(POINT+PC_CAPTURE_SIDE)==1 && fc_get_u8(POINT+PC_ACTOR_MARKER_STYLE)==41);
    assert(fc_get_u16(POINT+PC_CAPTURE_OPPONENT_A)==BLUE);
    assert(fc_get_u16(POINT+PC_CAPTURE_OPPONENT_B)==BLUE);
    assert(fc_get_u8(POINT+PC_ACTOR_U_SHIFT)==3 && fc_get_u8(PAIR+PC_ACTOR_V_SHIFT)==41);
    assert(fc_get_u32(POINT+PC_ACTOR_FLAGS)==FC_CAPTURE_SCRIPT_FLAG);
    scores(0,1,55);
    release();
    scores(1,1,55);
    assert(fc_get_u16(PILOT_A+PLAYER_LOSSES)==1 && !fc_get_u16(PILOT_B+PLAYER_LOSSES));
    assert(fc_get_u16(PILOT_A+PC_PLAYER_CAPTURE_COUNT)==1 && !fc_get_u16(PILOT_B+PC_PLAYER_CAPTURE_COUNT));
    finish();
}
static void same_team(void) {
    start(2);
    fc_set_u8(SECOND+PC_ACTOR_TEAM,RED);
    fc_set_u16(PILOT_B+PC_PLAYER_CAPTURE_COUNT,UINT16_MAX);
    assert(touch(SECOND) && touch(FIRST));
    scores(1,1,55);
    assert(fc_get_u16(PILOT_A+PC_PLAYER_CAPTURE_COUNT)==1);
    assert(fc_get_u16(PILOT_B+PC_PLAYER_CAPTURE_COUNT)==0);
    release();
    scores(1,1,55);
    assert(!fc_get_u16(PILOT_A+PLAYER_LOSSES) && !fc_get_u16(PILOT_B+PLAYER_LOSSES));
    finish();
}
static void captain_capture(void) {
    start(1);
    /* Sky Captain can capture from above. Human contact needs all three axes. */
    fc_set_u32(FIRST+PC_CAPTURE_Y,65536);
    fc_set_u32(CAPTAIN+PC_CAPTURE_Y,65536);
    assert(touch(FIRST));
    scores(0,0,55);
    assert(touch(CAPTAIN));
    scores(0,1,6);
    assert(fc_get_u8(POINT+PC_CAPTURE_SIDE)==2 && fc_get_u8(POINT+PC_ACTOR_MARKER_STYLE)==67);
    assert(fc_get_u8(PAIR+PC_ACTOR_U_SHIFT)==12 && fc_get_u8(POINT+PC_ACTOR_V_SHIFT)==52);
    assert(fc_get_u16(AI+PC_CPU_CAPTURE_COUNT)==1 && !fc_get_u16(AI+PC_CAPTAIN_COUNTDOWN));
    release();
    scores(1,1,8);
    assert(fc_get_u16(AI+CAPTAIN_LOSSES)==1 && !fc_get_u16(PILOT_A+PC_PLAYER_CAPTURE_COUNT));
    finish();
}
static void captain_release(int matching,int blocked) {
    start(1);
    assert(touch(FIRST));
    scores(1,0,55);
    fc_set_u8(POINT+PC_COMPONENT_FLAGS,FC_POSE_SUPPORT);
    fc_set_u32(PC_ACTOR_HEAD,FIRST);
    fc_set_u32(FIRST+PC_ACTOR_NEXT,SHOT);
    fc_set_u16(SHOT+PC_ACTOR_NUMBER,0xc000|110);
    fc_set_u32(SHOT+PC_ACTOR_ID,matching?438:439);
    fc_set_u32(POINT+PC_ACTOR_KILLER,0xc0000000u|438);
    suppress=blocked;
    release();
    assert(unlinks==1);
    scores(1,!blocked,matching && !blocked?7:55);
    assert(fc_get_u16(PILOT_A+PLAYER_LOSSES)==!blocked);
    assert(!fc_get_u16(AI+PC_CPU_CAPTURE_COUNT));
    assert(fc_get_u16(AI+PC_CAPTAIN_COUNTDOWN)==(blocked?101:0));
    finish();
}
int main(void) {
    two_players();
    same_team();
    captain_capture();
    captain_release(1,0);
    captain_release(0,0);
    captain_release(1,1);
    puts("capture scores and release attribution passed");
    return 0;
}
