/* Run a class 31 field against synthetic walkers. All impulses, clocks,
   damping and inbox operations go through the ordinary update. */
#include "player_slots.h"
#include <assert.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/force_release.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "terrain_queries.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "route_queries.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/physics/floor.h"
#include "platform/records.h"
#include "audio/game_audio.h"
/* Independent offsets into the synthetic class-31 records. */
enum {
    SIZE=6144, PC_FORCE_BUNDLE=4, PC_FORCE_DEFINITION=8, PC_FORCE_BUNDLE_GRAPH=24,
    PC_FORCE_DEF_HEIGHT=40, PC_FORCE_DEF_GAIN=58, PC_FORCE_DEF_PERIODS=60,
    PC_FORCE_ROUTE=160, PC_FORCE_RADIUS=308, PC_FORCE_GAIN=310,
    PC_FORCE_ON_TIME=312, PC_FORCE_OFF_TIME=314, PC_FORCE_SHAPE=317,
    PC_FORCE_TIMER=318, PC_FORCE_FLAGS=320, PC_FORCE_CHANNEL=321, PC_FORCE_SCALE=324,
    PC_FORCE_ON=128, PC_FORCE_REQUIRE_HOVER_BLEND=4, PC_FORCE_ACTIVE_MASK=129,
    PC_FORCE_RADIAL=1, PC_FORCE_ALONG_Z=2, PC_FORCE_ALONG_X=3
};
static uint32_t pc_force_history(uint32_t key,unsigned slot) {
    return key+284+12*slot;
}
static uint32_t field,player[2],body[2],source,bundle,request,boxes,variant;
static unsigned visits[8];
static void event(uint32_t code,uint32_t a,uint32_t b,uint32_t c) {
    visits[code]++;
    (void)a; (void)b; (void)c;
}
static uint32_t floor_sample(const volatile uint32_t point[3],int32_t rank) {
    assert(rank==-1);
    event(1,point[0],point[1],point[2]);return point[2]^17;
}
uint32_t fc_common_actor_method(FcActorMessage m) {
    event(3,m.method,m.actor,m.argument);return 123;
}
void fc_stop_actor_sound(int index) {
    event(4,index,0,0);fc_set_u32(field+PC_ACTOR_FLAGS,FC_ACTOR_CHANNEL_ACTIVE|0x82);
}
static void start_route(uint32_t cfg,uint32_t route,uint32_t graph,uint32_t actor) {
    assert(actor==field);
    event(5,cfg,route,graph);
    if(variant&1)fc_set_u32(bundle+PC_FORCE_BUNDLE_GRAPH,0);
}
uint32_t fc_run_expression(uint32_t p,uint32_t e,uint32_t v,uint32_t a) {
    (void)p; (void)e; (void)v; (void)a; assert(0); return 0;
}
static uint32_t update_route(uint32_t route,uint32_t elapsed,uint32_t actor) {
    event(6,route,elapsed,actor);
    fc_set_u32(actor+PC_ACTOR_X,fc_get_u32(actor+PC_ACTOR_X)+64);
    return variant&2;
}

static void setup(void) {
    assert(fc_game_storage_begin());
    field=fc_game_allocate(SIZE);assert(field);
    memset(fc_game_pointer(field),0,SIZE);
    request=field+512;source=field+640;bundle=field+768;boxes=field+1024;
    body[0]=field+1280;body[1]=field+1792;player[0]=field+2304;player[1]=field+3328;
    for(unsigned i=0;i<2;i++)fc_test_set_player(i,body[i]);
}
static void prepare(void) {
    fc_set_u32(request+PC_FORCE_DEFINITION,source);
    fc_set_u32(request+PC_FORCE_BUNDLE,bundle);
    fc_set_u16(field+PC_ACTOR_MODEL+PC_SHAPE_FRAME,0);
    fc_set_u32(boxes+PC_MODEL_CONTACT_BOXES,boxes);
    for(unsigned i=0;i<2;i++)fc_set_u32(body[i]+PC_ACTOR_PLAYER,player[i]);
}

static void tick(uint32_t elapsed) {
    assert(!fc_force_field_method(fc_actor_message(FC_ACTOR_TICK_METHOD,field,elapsed,0)));
}

static void start(unsigned count) {
    memset(fc_game_pointer(field),0,SIZE);
    memset(visits,0,sizeof visits);
    variant=0;
    prepare();
    fc_set_u32(PC_PLAYER_COUNT,count);
    fc_set_u32(field+PC_ACTOR_X,0x10000);
    fc_set_u32(field+PC_ACTOR_Y,0x20000);
    fc_set_u32(field+PC_ACTOR_Z,0x30000);
    for (unsigned i=0;i<2;i++) {
        fc_set_u32(body[i]+PC_ACTOR_X,0x10000+(i?64:-64));
        fc_set_u32(body[i]+PC_ACTOR_Y,0x20000);
        fc_set_u32(body[i]+PC_ACTOR_Z,0x30000);
        fc_set_u32(player[i]+PC_PLAYER_FORM_BLEND,65536);
    }
    fc_set_u16(field+PC_FORCE_RADIUS,24);
    fc_set_u16(field+PC_FORCE_GAIN,(uint16_t)-64);
    fc_set_u8(field+PC_FORCE_SHAPE,PC_FORCE_ALONG_X);
    fc_set_u8(field+PC_FORCE_FLAGS,PC_FORCE_ACTIVE_MASK);
    fc_set_u32(field+PC_FORCE_SCALE,0x10000000/24);
}

static void commands_and_blend(void) {
    start(2);
    uint32_t first=pc_force_history(field,0),second=pc_force_history(field,1);
    fc_set_u32(first,900);
    fc_set_u32(first+4,200);
    fc_set_u32(first+8,40);
    fc_set_u32(second+8,(uint32_t)-33);
    fc_set_u8(field+PC_FORCE_FLAGS,PC_FORCE_ON|PC_FORCE_REQUIRE_HOVER_BLEND);
    fc_set_u16(pc_inbox_slot(field,0),110);
    fc_set_u16(pc_inbox_slot(field,1),0x1723);
    fc_set_u16(pc_inbox_slot(field,2),110|(1<<8));
    tick(16);
    assert(fc_get_u16(pc_inbox_slot(field,0))==0x1723 && !fc_get_u8(pc_inbox_slot(field,1)));
    assert(fc_get_u8(field+PC_FORCE_FLAGS)==0x85);
    assert((int32_t)fc_get_u32(first)==-16 && !fc_get_u32(first+4) && fc_get_u32(first+8)==30);
    assert(fc_get_u32(second)==16 && (int32_t)fc_get_u32(second+8)==-25);
    fc_set_u32(player[0]+PC_PLAYER_FORM_BLEND,65535);
    fc_set_u32(player[1]+PC_PLAYER_FORM_BLEND,65537);
    tick(16);
    assert((int32_t)fc_get_u32(first)==-12 && fc_get_u32(first+8)==22);
    assert((int32_t)fc_get_u32(player[0]+PC_PLAYER_DISPLACEMENT_X)==-28);
    assert((int32_t)fc_get_u32(second+8)==-19);
    fc_set_u16(pc_inbox_slot(field,1),110);
    tick(16);
    assert(!fc_get_u32(first) && fc_get_u32(first+8)==22);
}

static void shared_clamp(void) {
    start(2);
    fc_set_u8(field+PC_FORCE_FLAGS,0x87);
    fc_set_u16(field+PC_FORCE_GAIN,64);
    fc_set_u32(player[0]+PC_PLAYER_FORM_BLEND,65535);
    fc_set_u32(body[1]+PC_ACTOR_X,0x10000+3);
    fc_set_u32(body[1]+PC_ACTOR_Y,0x20000-5);
    fc_set_u32(body[1]+PC_ACTOR_Z,0x30000+7);
    uint32_t history=pc_force_history(field,0);
    for (unsigned i=0;i<3;i++) fc_set_u32(history+4*i,1000);
    /* Both earlier limits lose to a real separation, including when
       the other pilot has left hover. */
    FcFieldRelease pass={FC_RELEASE_STOP,FC_RELEASE_STOP};
    FcActorMessage message=fc_actor_message(FC_ACTOR_TICK_METHOD,field,16,0);
    message.field_release=&pass;
    assert(!fc_force_field_method(message));
    /* Slot 1 runs first. Slot 0 fails the blend check, yet its movement
       is still clamped using slot 1's separation from the field. */
    const int32_t expected[]={-3,5,-7};
    for (unsigned i=0;i<3;i++) {
        assert((int32_t)fc_get_u32(history+4*i)==expected[i]);
        assert((int32_t)fc_get_u32(player[0]+PC_PLAYER_DISPLACEMENT_X+4*i)==expected[i]);
    }
    /* A direct update without an earlier pilot or actor just decays. */
    start(1);
    fc_set_u8(field+PC_FORCE_FLAGS,0x85);
    fc_set_u16(field+PC_FORCE_GAIN,64);
    fc_set_u32(player[0]+PC_PLAYER_FORM_BLEND,65535);
    fc_set_u32(history,40);
    fc_set_u32(history+8,-40u);
    tick(16);
    assert(fc_get_u32(history)==30 && fc_get_u32(history+8)==-30u);
}

static void check_release(FcFieldRelease *release,int x,int z,int want_x,int want_z) {
    start(1);
    fc_set_u8(field+PC_FORCE_FLAGS,PC_FORCE_ACTIVE_MASK|PC_FORCE_REQUIRE_HOVER_BLEND);
    fc_set_u16(field+PC_FORCE_GAIN,64);
    fc_set_u32(player[0]+PC_PLAYER_FORM_BLEND,0xfb00);
    uint32_t previous=pc_force_history(field,0);
    uint32_t pending=player[0]+PC_PLAYER_DISPLACEMENT_X;
    fc_set_u32(previous,x);
    fc_set_u32(previous+8,z);
    fc_set_u32(pending,120);
    fc_set_u32(pending+8,80);
    FcActorMessage message=fc_actor_message(FC_ACTOR_TICK_METHOD,field,8,0);
    message.field_release=release;
    assert(!fc_force_field_method(message));
    assert((int32_t)fc_get_u32(previous)==want_x);
    assert((int32_t)fc_get_u32(previous+8)==want_z);
    assert((int32_t)fc_get_u32(pending)==120+want_x);
    assert((int32_t)fc_get_u32(pending+8)==80+want_z);
}

static void leaving_hover(void) {
    FcFieldRelease pass={0};
    FcActorMessage other=fc_actor_message(FC_ACTOR_TICK_METHOD,0,8,0);
    /* A patrol followed by a flight limits both components. The sign
       change on X and the difference between the two orders matter. */
    pass=(FcFieldRelease){FC_RELEASE_FREE,FC_RELEASE_STOP};
    other.field_release=&pass;
    pass.x=FC_RELEASE_STEP;
    check_release(&pass,-232,412,8,0);
    check_release(&pass,-10,-20,-8,0);
    pass=(FcFieldRelease){FC_RELEASE_FREE,FC_RELEASE_STOP};
    other.field_release=&pass;
    check_release(&pass,-46,6676,-35,0);
    assert(other.field_release==&pass);
    pass.x=FC_RELEASE_ONE;
    check_release(&pass,-5,6956,1,0);
    /* An updated vehicle has refreshed its bounds. A stationary one has
       only supplied the elapsed step. A new broadcast starts uncapped. */
    other.field_release=&pass;
    assert(other.field_release==&pass);
    pass=(FcFieldRelease){FC_RELEASE_FREE,FC_RELEASE_FREE};
    check_release(&pass,-4,6986,-3,5239);
    pass=(FcFieldRelease){FC_RELEASE_FREE,FC_RELEASE_STEP};
    check_release(&pass,-4,6986,-3,8);
    FcFieldRelease next={0};
    check_release(&next,-232,412,-174,309);
    /* Repulsion is never clamped, even after a patrol update. */
    fc_set_u16(field+PC_FORCE_GAIN,(uint16_t)-64);
    FcActorMessage message=fc_actor_message(FC_ACTOR_TICK_METHOD,field,8,0);
    pass=(FcFieldRelease){FC_RELEASE_FREE,FC_RELEASE_STOP};
    other.field_release=&pass;
    message.field_release=&pass;
    assert(!fc_force_field_method(message));
    assert(fc_get_u32(pc_force_history(field,0)+8)==231);
}

static void clock_and_strength(void) {
    start(1);
    uint32_t flags=field+PC_FORCE_FLAGS,timer=field+PC_FORCE_TIMER;
    uint32_t first=pc_force_history(field,0),second=pc_force_history(field,1);
    fc_set_u8(flags,0xc1);
    fc_set_u16(timer,16);
    fc_set_u16(field+PC_FORCE_ON_TIME,47);
    fc_set_u16(field+PC_FORCE_OFF_TIME,9);
    fc_set_u32(first+8,40);
    fc_set_u32(second+8,777);
    tick(16);
    assert(!fc_get_u16(timer) && fc_get_u8(flags)==0xc1 && fc_get_u32(first+8)==30);
    tick(37);
    assert(fc_get_u16(timer)==9 && fc_get_u8(flags)==0x41 && fc_get_u32(first+8)==30);
    tick(9);
    assert(!fc_get_u16(timer) && fc_get_u32(second+8)==777);
    fc_set_u16(pc_inbox_slot(field,0),110);
    tick(2);
    assert(fc_get_u8(flags)==0xc0 && fc_get_u16(timer)==47);
    for (unsigned i=0;i<6;i++) assert(!fc_get_u32(first+i*4));
    fc_set_u16(timer,0x8000);
    tick(0x10001);
    assert(fc_get_u16(timer)==0x7fff && fc_get_u8(flags)==0xc0);
    fc_set_u8(flags,0xc1);
    fc_set_u16(timer,18);
    fc_set_u16(field+PC_FORCE_GAIN,0x8000);
    tick(0x10010);
    assert(fc_get_u16(timer)==2 && fc_get_u32(first)==0x01ffe000);
}

static void shapes(void) {
    start(1);
    uint32_t history=pc_force_history(field,0);
    fc_set_u32(body[0]+PC_ACTOR_X,0x10000);
    fc_set_u32(body[0]+PC_ACTOR_Z,0x30000+399);
    tick(16);
    assert(fc_get_u32(history)==16);
    fc_set_u32(body[0]+PC_ACTOR_Z,0x30000+400);
    tick(16);
    assert(fc_get_u32(history)==12);
    fc_set_u8(field+PC_FORCE_SHAPE,PC_FORCE_ALONG_Z);
    fc_set_u32(body[0]+PC_ACTOR_Z,0x30000+399);
    tick(16);
    assert(fc_get_u32(history+8)==16);
    start(1);
    fc_set_u8(field+PC_FORCE_FLAGS,0x83);
    fc_set_u8(field+PC_FORCE_SHAPE,PC_FORCE_RADIAL);
    fc_set_u32(body[0]+PC_ACTOR_X,0x10000);
    tick(16);
    assert((int32_t)fc_get_u32(history)==-16 && (int32_t)fc_get_u32(history+4)==-16);
    assert((int32_t)fc_get_u32(player[0]+PC_PLAYER_DISPLACEMENT_Y)==-16);
}

static void inactive_route(void) {
    start(0);
    fc_set_u8(field+PC_FORCE_FLAGS,PC_FORCE_ON);
    fc_set_u8(field+PC_FORCE_CHANNEL,26);
    fc_set_u32(field+PC_ACTOR_FLAGS,FC_ACTOR_CHANNEL_ACTIVE);
    fc_set_u8(field+PC_ACTOR_CHANNEL_HANDLE,(uint8_t)-7);
    fc_set_u8(field+PC_ACTOR_CHANNEL,99);
    fc_set_u32(field+PC_FORCE_ROUTE+PC_ROUTE_GRAPH,1);
    variant=2;
    tick(15);
    assert(visits[4]==1 && visits[6]==1 && fc_get_u32(field+PC_ACTOR_FLAGS)==0x82);
    assert(!fc_get_u8(field+PC_ACTOR_CHANNEL) && fc_get_u32(field+PC_ACTOR_BOUND_CENTER)==0x10040);
    fc_set_u16(pc_inbox_slot(field,0),110|(1<<8));
    tick(15);
    assert(fc_get_u8(field+PC_ACTOR_CHANNEL)==26 && fc_get_u32(field+PC_ACTOR_BOUND_CENTER)==0x10080);
}

int main(void) {
    fc_test_routes((FcRouteHooks){ .start=start_route, .update=update_route });
    fc_test_terrain(NULL,floor_sample,NULL,NULL);
    setup();
    start(1);
    assert(fc_force_field_method(fc_actor_message(FC_ACTOR_SIZE_METHOD,field,0,0))==328);
    fc_set_u16(source+PC_FORCE_DEF_PERIODS,256);
    fc_set_u16(source+PC_FORCE_DEF_PERIODS+2,512);
    fc_set_u16(source+PC_FORCE_DEF_GAIN,300);
    assert(!fc_force_field_method(fc_actor_message(FC_ACTOR_INIT_METHOD,field,request,0)));
    assert(visits[1]==2 && visits[3]==1 && visits[5]==1);
    assert(fc_get_u16(field+PC_FORCE_TIMER)==300 && fc_get_u16(field+PC_FORCE_OFF_TIME)==600);
    assert(fc_get_u16(field+PC_FORCE_GAIN)==256 && !fc_get_u32(field+PC_FORCE_SCALE));
    commands_and_blend();
    shared_clamp();
    leaving_hover();
    clock_and_strength();
    shapes();
    inactive_route();
    fc_game_release(field);
    fc_game_storage_end();
    return 0;
}
