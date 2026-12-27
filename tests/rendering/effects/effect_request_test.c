/* One real pool exercises immediate, chained, deferred and rejected
   effect requests. Presentation and actor callbacks record their order. */
#include "record_setup.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "rendering/effects/rewrite_ribbon_layout.h"
#include "rendering/effects/native_effectsvc.h"
#include "rendering/view/rewrite_view_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "gameplay/physics/floor.h"
#include "resources/game_pool.h"
#include "resources/effect_catalogue.h"
#include "platform/records.h"
#include <assert.h>

enum { FIRST=TEST_RECORD(0x5000),SECOND=TEST_RECORD(0x5100),ACTOR=TEST_RECORD(0x5200),OTHER=TEST_RECORD(0x5600) };
static uint32_t events[32],count;
static const void *expected;
static int reject,replace_source;

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target;
    assert(message.actor==ACTOR && message.method==16);
    /* The attachment must already have captured the actor's texture shifts. */
    fc_set_u16(ACTOR+146,0);
    events[count++]=100;
    return 17;
}

uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message) {
    assert(handler==fc_get_u32(message.owner+PC_FX_METHOD));
    if (message.method==FC_FX_METHOD_START) {
        assert(message.overrides==expected);
        if (reject) {
            uint32_t link=fc_get_u32(message.owner+PC_FX_ATTACHMENT);
            assert(link && link==fc_get_u32(PC_FX_ATTACHMENTS));
            assert(fc_get_u8(link+64)==0x21 && fc_get_u8(link+65)==0xb4 && fc_get_u8(link+66)==17);
        }
        expected=NULL;
        events[count++]=handler;
        return !reject;
    }
    assert(!message.overrides);
    events[count++]=200+message.method;
    return 1;
}

void fc_shake_view(uint32_t actor,uint32_t power) {
    assert((actor==ACTOR || actor==OTHER) && power==300);
    if (replace_source && actor==OTHER) fc_set_u32(PC_AREA_PENDING_SOURCE,OTHER);
    events[count++]=101;
}

void fc_sound_event(uint32_t cue,uint32_t actor) {
    assert(cue==42 && actor==ACTOR);
    events[count++]=102;
}

void fc_sound_point(uint32_t cue,uint32_t x,uint32_t z) {
    assert(cue==7 && x==123 && z==456);
    assert(fc_get_u32(PC_FX_NEWEST));
    events[count++]=103;
}

void fc_area_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,uint32_t source) {
    assert(origin[0]==123 && origin[1]==234 && origin[2]==456);
    assert(power==31 && radius==55 && source==(replace_source?OTHER:0));
    events[count++]=104;
}

uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    (void)point; (void)normal; (void)material; (void)support;
    assert(0);
    return 0;
}
uint32_t fc_create_ring(uint32_t definition) { (void)definition; assert(0); return 0; }
uint32_t fc_create_cloud(uint32_t definition) { (void)definition; assert(0); return 0; }
uint32_t fc_create_glow(uint32_t definition) { (void)definition; assert(0); return 0; }
uint32_t fc_create_sprite_effect(uint32_t definition) { (void)definition; assert(0); return 0; }

static void install(uint32_t definition,unsigned bank,uint8_t id,uint8_t kind,uint8_t mode) {
    memset(fc_game_pointer(definition),0,100);
    fc_set_u8(definition+4,kind);
    fc_set_u8(definition+20,id);
    fc_set_u32(PC_FX_DEFINITIONS+fc_effect_bank_offset(bank,id),definition);
    fc_set_u8(fc_effect_control(id,bank),mode);
}

static void chain(void) {
    count=0;
    uint8_t bytes[77]={0};
    uint8_t *overrides=bytes+1;
    const uint32_t scale=3840,point[3]={123,234,456};
    memcpy(overrides,&scale,4);
    memcpy(overrides+16,point,sizeof point);
    overrides[72]=13;
    overrides[73]=1|4|32;
    expected=overrides;
    install(FIRST,1,7,FC_EFFECT_PIECES,1);
    install(SECOND,1,8,FC_EFFECT_STRAND,1);
    fc_set_u8(FIRST+21,8);
    fc_set_u8(FIRST+22,7);
    fc_set_u16(FIRST+46,31);
    fc_set_u16(FIRST+48,55);
    fc_set_u16(FIRST+50,16|64);
    fc_set_u8(FIRST+73,60);
    fc_set_u16(SECOND+50,8);
    fc_set_u16(SECOND+54,22);
    fc_set_u16(SECOND+56,3);
    uint32_t first=fc_request_effect(0,0x10007,overrides,1,999);
    assert(first && count==6);
    assert(events[0]==FC_FX_FRAGMENT && events[1]==101 && events[2]==101);
    assert(events[3]==104 && events[4]==103 && events[5]==FC_FX_STRAND);
    uint32_t second=fc_get_u32(PC_FX_NEWEST);
    assert(second && fc_get_u32(second)==first);
    uint32_t link=fc_get_u32(first+PC_FX_ATTACHMENT);
    assert(link && fc_get_u32(second+PC_FX_ATTACHMENT)==link);
    assert(!fc_get_u16(link+64) && fc_get_u8(link+66)==1);
    assert(fc_get_u16(link+PC_FX_LINK_COUNT)==2 && fc_get_u16(link+PC_FX_LINK_RETAINED)==2);
    assert(fc_get_u32(link+PC_FX_LINK_HANDLER)==999 && fc_get_u8(link+PC_FX_LINK_FLAGS)==12);
    assert(fc_get_u8(first+125)==50 && fc_get_u16(second+10)==66);
    assert(fc_get_u8(first+PC_FX_FLAGS)&FC_FX_DELAY_DONE);
    assert(!fc_get_u8(first+PC_FX_SUCCESSOR));
    assert(fc_get_u16(second+PC_FX_WIDTH)==240 && fc_get_u8(second+PC_FX_SELECTOR)==13);
    assert(!memcmp(fc_game_pointer(first+PC_FX_POSE),fc_game_pointer(second+PC_FX_POSE),48));
}

static void queue_and_reject(void) {
    count=0;
    install(FIRST,0,9,FC_EFFECT_RIBBON,4);
    assert(!fc_request_effect(0,9,NULL,0,0));
    assert(!fc_request_effect(ACTOR,9,NULL,0,0));
    assert(!fc_get_u32(PC_FX_PROXIMITY));
    fc_set_u32(ACTOR+PC_ACTOR_ID,115);
    uint8_t placement[76]={0};
    assert(!fc_request_effect(ACTOR,9,placement,0,44));
    uint32_t queued=fc_get_u32(PC_FX_PROXIMITY);
    assert(queued && !fc_get_u32(queued+PC_FX_REQUEST_OVERRIDES));
    assert(fc_get_u32(queued+PC_FX_REQUEST_OWNER_ID)==115);
    assert(fc_get_u8(queued+PC_FX_REQUEST_ID)==9);
    assert(!fc_request_effect(ACTOR,9,NULL,1,0) && !count);

    uint32_t previous=fc_get_u32(PC_FX_NEWEST);
    fc_set_u8(fc_effect_control(9,0),5);
    fc_set_u8(ACTOR+146,0x21);
    fc_set_u8(ACTOR+147,0xb4);
    reject=1;
    assert(!fc_request_effect(ACTOR,9,NULL,0,0));
    assert(count==3 && events[0]==100 && events[1]==FC_FX_RIBBON);
    assert(events[2]==200+FC_FX_METHOD_RELEASE);
    assert(fc_get_u32(PC_FX_NEWEST)==previous);
    reject=0;
}

static void listeners(void) {
    count=0;
    install(FIRST,0,64,FC_EFFECT_STRAND,0);
    fc_set_u8(FIRST+22,42);
    fc_set_u32(PC_VIEW_CENTERS,0x20000);
    fc_set_u32(PC_VIEW_CENTERS+8,0x20000);
    assert(!fc_request_effect(0,64,NULL,0,0) && !count);
    fc_set_u32(PC_VIEW_CENTERS+8,0);
    assert(fc_request_effect(0,64,NULL,0,0));
    assert(count==1 && events[0]==FC_FX_STRAND);
    fc_set_u32(OTHER+PC_ACTOR_X,16384);
    assert(fc_request_effect(0,64,NULL,0,0));
    assert(count==3 && events[2]==102);
}

static void cyclic_successors(void) {
    install(FIRST,1,255,FC_EFFECT_STRAND,1);
    install(SECOND,1,31,FC_EFFECT_STRAND,1);
    fc_set_u8(FIRST+21,31);
    fc_set_u8(SECOND+21,255);
    count=0;
    for (unsigned i=1;i<=2;i++) {
        uint32_t owner=fc_request_effect(0,255,NULL,1,0);
        uint32_t child=fc_get_u32(PC_FX_NEWEST);
        assert(owner && child!=owner && fc_get_u32(child)==owner);
        assert(!fc_get_u8(child+PC_FX_SUCCESSOR) && count==2*i);
    }
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    fc_arena_reset();
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_set_u32(PC_PLAYER_ACTORS,ACTOR);
    fc_set_u32(PC_PLAYER_ACTORS+4,OTHER);
    chain();
    /* The chain owns the pending source until impact creation returns.
       Damage must see the latest value after both camera callbacks. */
    replace_source=1;
    fc_set_u32(0x4a2cb4,ACTOR);
    chain();
    assert(fc_get_u32(0x4a2cb4)==OTHER);
    fc_set_u32(PC_AREA_PENDING_SOURCE,0);
    replace_source=0;
    queue_and_reject();
    listeners();
    cyclic_successors();
    fc_arena_release_pools();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
