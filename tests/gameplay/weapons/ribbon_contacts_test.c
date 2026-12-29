/* Exercise the requests through real point and chain callbacks.
   Test doubles change live ownership, target flags and the roster. */
#include "active_slots.h"
#include "record_setup.h"
#include <assert.h>
#include "gameplay/actors/actor_callbacks.h"
#include "terrain_queries.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "math/native_math.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_request.h"
#include "record_pool_queries.h"
void fc_shot_point(uint32_t source,uint32_t parent,uint32_t target,uint32_t model,uint8_t socket,uint32_t amount);
void fc_trace_mounts(void (*replace)(uint32_t,uint32_t),void (*socket)(uint32_t,uint32_t));


enum {
    NODE=TEST_RECORD(0),SOURCE=TEST_RECORD(0x1000),OTHER=TEST_RECORD(0x2000),TARGET=TEST_RECORD(0x3000),MODEL=TEST_RECORD(0x4000),
    AMOUNT=TEST_RECORD(0x5000),LINK=TEST_RECORD(0x6000),OWNER=TEST_RECORD(0x7000),DEFINITION=TEST_RECORD(0x8000),LEAF=TEST_RECORD(0x9000),
    PLAYER=TEST_RECORD(0xa000),EFFECT=TEST_RECORD(0xb000),OLDER=TEST_RECORD(0xc000),ROOTS=TEST_RECORD(0x10000)
};
enum { CENTER=1,TAKE,SOCKET,EFFECT_REQ,IMPACT,FINAL,RAY };
static struct {
    uint32_t fail,hit,change,detach,clip[3],far;
    uint32_t views,allocations,sockets,issued,impacts,finals,rays,events[320],count;
    uint32_t view[3],from[12][3],to[12][3],actors[96][5],effect[96][13];
} seen;
static void record(unsigned event) {
    assert(seen.count<sizeof seen.events/sizeof *seen.events);
    seen.events[seen.count++]=event;
}
uint32_t fc_take_record(uint32_t pool) {
    record(TAKE);
    assert(pool==PC_AREA_POINTS);
    seen.allocations++;
    return (seen.fail&1)?0:NODE;
}
static void observe_socket(uint32_t model,uint32_t slot) {
    record(SOCKET);
    assert(model==MODEL && slot<128);
    seen.sockets++;
}
void fc_effect_center(uint32_t player,volatile uint32_t point[3]) {
    record(CENTER);
    assert(player<3);
    seen.view[seen.views++]=player;
    point[0]=player || seen.far?0x60000:0;
    point[1]=point[2]=0;
}
uint32_t fc_request_effect(uint32_t source,uint32_t code,const void *overrides,
                           uint32_t bank,uint32_t handler) {
    record(EFFECT_REQ);
    assert(seen.issued<96);
    uint32_t *request=seen.effect[seen.issued++];
    request[0]=source;
    request[1]=(uint8_t)code;
    request[2]=bank;
    request[3]=handler;
    request[4]=fc_get_u32(PC_AREA_PENDING_SOURCE);
    if (overrides) {
        const uint8_t *bytes=overrides;
        request[5]=bytes[73];
        if (bytes[73]&1) memcpy(request+6,bytes,4);
        if (bytes[73]&4) memcpy(request+7,bytes+16,12);
        if (bytes[73]&32) request[10]=bytes[72];
        if (bytes[73]&64) memcpy(request+11,bytes+68,4);
    }
    if (seen.change && handler) fc_set_u16(AMOUNT,72);
    if (seen.change && !handler && request[4]) fc_set_u32(NODE+PC_AREA_SOURCE,OTHER);
    return (seen.fail&2)?0:EFFECT;
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    record(IMPACT);
    assert(target==FC_ACTOR_FLIGHT && message.method==FC_HIT_IMPACT && seen.impacts<96);
    uint32_t *impact=seen.actors[seen.impacts++];
    impact[0]=message.actor;
    impact[1]=message.impact->id;
    impact[2]=message.impact->source;
    impact[3]=message.impact->amount;
    impact[4]=message.impact->kind;
    if (seen.change) {
        fc_set_u8(NODE+PC_POINT_FLAGS,FC_POINT_STOP_AFTER_HIT);
        fc_test_set_active_count(2);
        fc_set_u16(NODE+PC_AREA_AMOUNT,81);
    }
    return 17;
}
uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message) {
    record(FINAL);
    assert(handler==FC_FX_RIBBON && message.owner==OWNER && message.method==FC_FX_METHOD_FINAL);
    seen.finals++;
    if (seen.detach) fc_set_u32(NODE+PC_AREA_SOURCE,0);
    return 0;
}
static uint32_t trace(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
    record(RAY);
    assert(mode==1 && !height && hit && seen.rays<12);
    memcpy(seen.from[seen.rays],start,12);
    memcpy(seen.to[seen.rays],end,12);
    if (++seen.rays!=seen.hit) return 0;
    memcpy(hit,seen.clip,12);
    return 0x100;
}

static void roots(void) {
    fc_set_u32(PC_NORM_TABLE,ROOTS);
    fc_build_norm_table(fc_game_pointer(ROOTS));
}
static uint32_t leaf(unsigned i) { return LEAF+i*64; }
static uint32_t actor(unsigned i) { return TARGET+i*256; }
static void setup(unsigned count) {
    memset(&seen,0,sizeof seen);
    memset(fc_game_pointer(NODE),0,0x10000);
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_test_set_active_count(0);
    fc_set_u32(PC_AREA_POINTS+PC_AREA_LIST_FIRST,0);
    fc_set_u32(PC_AREA_PENDING_SOURCE,0);
    fc_set_u32(OWNER+PC_FX_DEFINITION,DEFINITION);
    fc_set_u32(OWNER+PC_FX_METHOD,FC_FX_RIBBON);
    fc_set_u32(OWNER+PC_FX_ATTACHMENT,LINK);
    fc_set_u8(DEFINITION+PC_FX_DEF_KIND,FC_AREA_RIBBON);
    fc_set_u32(LINK+PC_FX_LINK_HANDLER,NODE+PC_AREA_HANDLER);
    fc_set_u32(LINK+PC_FX_LINK_SOURCE,MODEL);
    fc_set_u32(NODE+PC_AREA_HANDLER,NODE);
    fc_set_u32(NODE+PC_AREA_SOURCE,SOURCE);
    fc_set_u32(NODE+PC_AREA_REMAINING,50);
    fc_set_u16(NODE+PC_AREA_AMOUNT,21);
    fc_set_u8(NODE+PC_AREA_IMPACT_EFFECT,9);
    fc_set_u8(NODE+PC_CHAIN_IMPACT_KIND,4);
    fc_set_u32(SOURCE+PC_ACTOR_ID,28);
    fc_set_u8(SOURCE+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u32(SOURCE+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u8(OTHER+PC_ACTOR_CLASS,FC_CLASS_PLAYER_PROXY);
    fc_set_u32(OTHER+PC_PROXY_OWNER,SOURCE);
    fc_set_u16(SOURCE+PC_ACTOR_NUMBER,14);
    fc_set_u8(SOURCE+PC_ACTOR_TEAM,1);
    fc_set_u32(MODEL+28+8,65536);
    memcpy(fc_game_pointer(MODEL+40),(uint32_t[]){16,48,64},12);
    fc_set_u16(AMOUNT,70);
    fc_set_u8(AMOUNT+14,11);
    fc_set_u8(AMOUNT+15,12);
    fc_set_u16(OWNER+PC_RIBBON_SPACING,1024);
    if (count) fc_set_u32(OWNER+PC_RIBBON_FIRST_LEAF,LEAF);
    for (unsigned i=0;i<count;i++) {
        if (i+1<count) fc_set_u32(leaf(i)+PC_LEAF_NEXT,leaf(i+1));
        fc_set_u32(leaf(i)+PC_LEAF_X,(i+1)*0x4000);
        fc_set_u16(leaf(i)+PC_LEAF_RADIUS,1024+i);
    }
    for (unsigned i=0;i<12;i++) {
        fc_test_set_active_slot(i,actor(i));
        fc_set_u32(actor(i)+PC_ACTOR_METHOD,FC_ACTOR_FLIGHT);
        fc_set_u32(actor(i)+PC_ACTOR_ID,50+i);
        fc_set_u16(actor(i)+PC_ACTOR_NUMBER,61+i);
        fc_set_u32(actor(i)+PC_ACTOR_BOUND_CENTER,0x4000);
        fc_set_u16(actor(i)+PC_AREA_ACTOR_RADIUS,512);
    }
}
static uint32_t point(unsigned method,uint32_t argument) {
    return fc_point_attachment((FcEffectMessage){.method=method,.owner=OWNER,
                                .argument=argument,.extra=1});
}
static void chain(unsigned method,uint32_t argument) {
    fc_chain_attachment((FcEffectMessage){.method=method,.owner=OWNER,.argument=argument});
}
static void requests(void) {
    setup(0);
    seen.far=1;
    fc_shot_point(SOURCE,OTHER,TARGET,MODEL,0,AMOUNT);
    assert(seen.views==2 && !seen.allocations);
    setup(0);
    seen.change=1;
    fc_shot_point(SOURCE,OTHER,TARGET,MODEL,3,AMOUNT);
    assert(seen.views==2 && seen.allocations==1 && seen.issued==1 && seen.sockets==1);
    assert(seen.effect[0][2]==1);
    assert(fc_get_u32(NODE+PC_AREA_ORIGIN)==16 && fc_get_u32(NODE+PC_AREA_ORIGIN+8)==64);
    assert(seen.effect[0][5]==96 && seen.effect[0][10]==3 && seen.effect[0][11]==MODEL);
    assert(fc_get_u32(NODE+PC_AREA_PARENT)==OTHER && fc_get_u16(NODE+PC_AREA_AMOUNT)==72);
    assert(fc_get_u32(NODE+PC_AREA_SOURCE_ID)==28 && fc_get_u32(NODE+PC_AREA_RECIPIENT_ID)==50);
    setup(0);
    fc_set_u32(PC_AREA_POINTS+PC_AREA_LIST_FIRST,OLDER);
    fc_set_u32(OLDER+PC_AREA_SOURCE,SOURCE);
    fc_set_u8(OLDER+PC_POINT_FLAGS,FC_AREA_ENDING);
    fc_set_u32(OLDER+PC_AREA_NEXT,NODE);
    fc_set_u32(NODE+PC_AREA_REMAINING,3);
    fc_shot_point(SOURCE,OTHER,TARGET,MODEL,0,AMOUNT);
    assert(!seen.allocations && fc_get_u32(NODE+PC_AREA_REMAINING)==50);
    assert(fc_get_u32(NODE+PC_AREA_RECIPIENT)==TARGET);
    setup(0);
    seen.fail=2;
    fc_shot_point(SOURCE,OTHER,TARGET,MODEL,255,AMOUNT);
    assert(!seen.sockets && seen.effect[0][5]==64);
    assert(fc_get_u8(NODE+PC_POINT_FLAGS)==FC_AREA_RELEASE);
}
static void points(void) {
    setup(2);
    seen.change=1;
    seen.hit=2;
    seen.clip[2]=3072;
    fc_set_u32(NODE+PC_AREA_RECIPIENT,TARGET);
    fc_set_u8(actor(1)+PC_ACTOR_TEAM,1);
    fc_set_u8(actor(1)+PC_ACTOR_CLASS,25);
    point(1,50);
    assert(!seen.finals && seen.impacts==3 && seen.rays==2 && seen.issued==1);
    assert(seen.actors[0][3]==21 && seen.actors[1][3]==81 && seen.actors[2][0]==actor(1));
    assert(fc_get_u8(LEAF+PC_LEAF_LIFE)==10 && !fc_get_u8(leaf(1)+PC_LEAF_LIFE));
    assert(seen.effect[0][2]==1);
    assert(seen.effect[0][9]==3072 && seen.effect[0][6]==1025*16);
    point(1,1);
    assert(seen.finals==1 && (fc_get_u8(NODE+PC_POINT_FLAGS)&FC_AREA_ENDING));
    setup(0);
    fc_set_u16(OWNER+PC_RIBBON_FLOW+4,1024);
    point(3,0);
    uint32_t speed=fc_get_u16(NODE+PC_POINT_FLOW);
    assert(speed>0);
    fc_set_u32(SOURCE+PC_MOTION_SPEED,19);
    fc_set_u32(SOURCE+PC_MOTION_DIRECTION+8,65536);
    uint32_t flow=point(4,LEAF+PC_LEAF_X);
    assert(fc_get_u16(flow+4)==speed+304);
    fc_set_u32(NODE+PC_AREA_SOURCE,0);
    assert(fc_get_u16(point(4,LEAF+PC_LEAF_X)+4)==speed);
    point(2,0);
    assert(fc_get_u8(NODE+PC_POINT_FLAGS)&FC_AREA_RELEASE);
}
static void chains(void) {
    setup(1);
    seen.detach=1;
    seen.hit=1;
    chain(1,51);
    assert(seen.finals==1 && seen.rays==1 && seen.issued==1);
    assert(fc_get_u8(LEAF+PC_LEAF_FLAGS)==1 && fc_get_u8(OWNER+PC_FX_FLAGS)==1);
    assert(fc_get_u8(NODE+PC_CHAIN_WALL_WAIT)==5);
    setup(3);
    seen.hit=1;
    seen.clip[0]=0x1000;
    chain(1,3);
    assert(!seen.impacts && seen.issued==1 && seen.effect[0][4]==SOURCE);
    assert(fc_get_u8(leaf(1)+PC_LEAF_FLAGS)==1 && fc_get_u32(LEAF+PC_LEAF_X)==0x1000);
    assert(!fc_get_u32(PC_AREA_PENDING_SOURCE) && fc_get_u8(EFFECT+PC_FX_MODE)==8);
    setup(4);
    seen.hit=1;
    seen.clip[0]=0x5000;
    chain(1,3);
    assert(fc_get_u32(leaf(1)+PC_LEAF_X)==0x5000 && fc_get_u8(leaf(2)+PC_LEAF_FLAGS)==1);
    assert(seen.effect[0][6]==1024*16);
    setup(2);
    fc_test_set_active_count(12);
    for (unsigned i=1;i<12;i++) fc_set_u32(actor(i)+PC_ACTOR_BOUND_CENTER,i&1?0x6000:0x8000);
    chain(1,3);
    assert(seen.impacts==10 && seen.actors[0][0]==actor(1));
    assert(fc_get_u8(NODE+PC_CHAIN_TARGET_COUNT)==10 && seen.issued==10);
    chain(1,2);
    assert(seen.impacts==10);
}
int main(void) {
    assert(fc_test_world_begin());
    fc_trace_mounts(NULL,observe_socket);
    fc_test_terrain(NULL,NULL,trace,NULL);
    roots();
    requests();
    points();
    chains();
    fc_game_storage_end();
    return 0;
}
