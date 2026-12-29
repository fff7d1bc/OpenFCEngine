/* Timed effects, scripted cancellation and the camera-proximity queue.
   Record the arguments observed by downstream generators and allocators. */
#include "record_setup.h"
#include "actor_effect_queries.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/effect_update.h"
#include "rendering/effects/native_effectsvc.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "sprite_queries.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/impact.h"
#include "platform/records.h"
#include "resources/effect_catalogue.h"
#include "resources/game_pool.h"
#include <assert.h>

enum {
    ACTOR=TEST_RECORD(0x5000), OTHER=TEST_RECORD(0x5400), EFFECT=TEST_RECORD(0x5800), CHILD=TEST_RECORD(0x5a00),
    DEFINITION=TEST_RECORD(0x6000), LINK=TEST_RECORD(0x7000), REQUEST=TEST_RECORD(0x8000),
    PLACEMENT=TEST_RECORD(0x9000), AGGREGATE=TEST_RECORD(0xa000), POOL=TEST_RECORD(0xb000)
};
static struct {
    uint32_t events[128],count;
    uint32_t spawned[5],requested[32],actors[32],banks[32],requests,attached;
    uint32_t taken,renew,fail,freed,replace;
} seen;

static void event(uint32_t value) {
    assert(seen.count<128);
    seen.events[seen.count++]=value;
}
void fc_pool_free(uint32_t key) {
    if (key) event(key);
    ++seen.freed;
}
uint32_t fc_pool_take(uint32_t pool) {
    assert(pool==POOL);
    return pool+8*++seen.taken;
}
uint32_t fc_request_effect(uint32_t actor,uint32_t code,const void *overrides,
                           uint32_t bank,uint32_t handler) {
    assert(!overrides && !handler && seen.requests<32);
    seen.requested[seen.requests]=(uint8_t)code;
    seen.actors[seen.requests]=actor;
    seen.banks[seen.requests++]=bank;
    event(0x10000*fc_get_u8(PC_FX_INJURY_PUBLISH)+(uint8_t)code);
    return 0;
}
uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message) {
    assert(handler==fc_get_u32(message.owner+PC_FX_METHOD));
    event(message.method);
    event(message.owner);
    if (seen.replace && message.method==FC_FX_METHOD_STOP)
        fc_set_u32(message.owner+PC_FX_NEXT,seen.replace);
    return seen.renew;
}
void fc_remove_sprite(uint32_t node) { event(node); }
void fc_effect_center(uint32_t player,volatile uint32_t point[3]) {
    point[0]=player*0x50000;
    point[1]=0;
    point[2]=0;
}
uint32_t fc_attach_effect(uint32_t owner,uint32_t code,uint32_t bank,
                          const void *overrides,uint32_t handler,int force) {
    assert(!handler && force);
    (void)overrides;
    ++seen.attached;
    event(owner);
    event((bank<<8)|(uint8_t)code);
    return seen.fail==1?0:LINK;
}
uint32_t fc_spawn_effect(uint32_t link,uint32_t parent,uint32_t code,
                         const void *overrides,uint32_t bank) {
    event(256+(uint8_t)code);
    seen.spawned[0]=link;
    seen.spawned[1]=parent;
    seen.spawned[2]=(uint8_t)code;
    seen.spawned[3]=bank;
    seen.spawned[4]=overrides!=NULL;
    return seen.fail==2?0:CHILD;
}

static void clear(void) {
    fc_test_world_clear();
    fc_set_u8(OTHER+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    memset(&seen,0,sizeof seen);
}
static uint32_t define(unsigned bank,unsigned id,unsigned next) {
    uint32_t definition=DEFINITION+256*(id+8*bank);
    fc_set_u32(PC_FX_DEFINITIONS+fc_effect_bank_offset(bank,id),definition);
    fc_set_u8(definition+PC_FX_DEF_ID,id);
    fc_set_u8(definition+PC_FX_DEF_SUCCESSOR,next);
    return definition;
}
static void classification(void) {
    clear();
    /* Roots 1 and 4 share a cycle. The first path includes an extra
       step into it. That step is marked even though it never recurs. */
    define(0,1,5);
    define(0,5,2);
    define(0,2,3);
    define(0,3,2);
    define(0,4,3);
    fc_set_u8(define(1,1,0)+PC_FX_DEF_KIND,FC_EFFECT_RING);
    fc_set_u16(define(1,2,0)+PC_FX_DEF_PERIOD,1);
    fc_set_u32(PC_FX_AGGREGATE_POOL,POOL);
    fc_set_u32(pc_fx_bucket(0),EFFECT);
    fc_set_u32(PC_FX_AGGREGATES+4,AGGREGATE);
    fc_set_u8(AGGREGATE,6);
    fc_set_u8(ACTOR+PC_ACTOR_BANDS,1);
    fc_set_u8(OTHER+PC_ACTOR_BANDS,1);
    fc_queue_actor_effect(ACTOR);
    fc_queue_actor_effect(OTHER);
    assert(!seen.requests && seen.taken==2);
    fc_set_u8(AGGREGATE,9);
    fc_drain_actor_effects();
    assert(!fc_get_u8(fc_effect_control(1,0)) && !fc_get_u8(fc_effect_control(4,0)));
    assert(fc_get_u8(fc_effect_control(5,0))==4);
    assert(fc_get_u8(fc_effect_control(2,0))==4 && fc_get_u8(fc_effect_control(3,0))==4);
    assert(fc_get_u8(fc_effect_control(1,1))==4 && fc_get_u8(fc_effect_control(2,1))==4);
    assert(seen.requests==2 && seen.actors[0]==OTHER && seen.actors[1]==ACTOR);
    assert(seen.requested[0]==9 && seen.banks[0]==1 && !seen.banks[1]);
    assert(seen.freed==1 && !fc_get_u32(PC_FX_AGGREGATE_POOL));
}
static void timer(void) {
    clear();
    uint32_t definition=define(0,1,0);
    fc_set_u32(EFFECT+PC_FX_DEFINITION,definition);
    fc_set_u8(EFFECT+PC_FX_MODE,FC_FX_MODE_BANK);
    fc_set_u8(EFFECT+PC_FX_FLAGS,FC_FX_RENEW);
    fc_set_u8(EFFECT+PC_FX_REPEATS,1);
    fc_set_u16(EFFECT+PC_FX_REPEAT_TIMER,11);
    fc_set_u16(EFFECT+PC_FX_FINAL_TIMER,5);
    fc_set_u8(EFFECT+PC_FX_POLICY_HIGH,FC_FX_AT_LAST_REPEAT);
    fc_set_u8(EFFECT+PC_FX_SUCCESSOR,28);
    fc_set_u16(EFFECT+PC_FX_LIMIT,4);
    fc_set_u16(CHILD+PC_FX_POLICY,0xffff);
    assert(!fc_age_effect(EFFECT,12));
    assert(seen.events[0]==1 && seen.events[2]==FC_FX_METHOD_FINAL);
    assert(seen.spawned[1]==EFFECT && seen.spawned[2]==28 && seen.spawned[3]==1);
    assert(fc_get_u16(CHILD+PC_FX_POLICY)==0xf7ff);
    assert(fc_get_u16(CHILD+PC_FX_LIMIT)==4 && fc_get_u8(CHILD+PC_FX_REPEATS)==255);
    fc_set_u8(EFFECT+PC_FX_FLAGS,FC_FX_REMOVE);
    fc_set_u8(definition+PC_FX_DEF_KIND,FC_EFFECT_SPRITE);
    fc_set_u16(EFFECT+PC_FX_DELAY,9);
    fc_set_u32(EFFECT+PC_FX_AUXILIARY,PLACEMENT);
    assert(!fc_age_effect(EFFECT,7) && fc_get_u8(EFFECT+PC_FX_FLAGS)==FC_FX_DEFER);
    assert(!fc_get_u32(EFFECT+PC_FX_AUXILIARY) && seen.events[seen.count-1]==PLACEMENT);
}
static void injury(void) {
    clear();
    fc_set_u32(PC_FX_ACTIVE,EFFECT);
    fc_set_u32(EFFECT+PC_FX_ATTACHMENT,LINK);
    fc_set_u32(LINK+PC_FX_LINK_OWNER,ACTOR);
    fc_set_u8(EFFECT+PC_FX_MODE,FC_FX_MODE_STOP);
    fc_set_u32(PC_FX_AGGREGATES+4,AGGREGATE);
    fc_set_u8(ACTOR+PC_ACTOR_BANDS,1);
    fc_set_u16(ACTOR+PC_ACTOR_HEALTH,25);
    fc_set_u16(ACTOR+PC_ACTOR_MAX_HEALTH,100);
    fc_set_u8(AGGREGATE+7,10);
    fc_set_u8(AGGREGATE+11,21);
    fc_set_u8(AGGREGATE+23,54);
    fc_publish_injury_effects(ACTOR,0xfff2);
    assert(seen.events[0]==FC_FX_METHOD_STOP);
    assert(seen.events[2]==0x10015 && seen.events[3]==0x10036);
    assert(!fc_get_u8(PC_FX_INJURY_PUBLISH));
    fc_publish_injury_effects(ACTOR,4);
    assert(seen.requests==3 && seen.requested[2]==10);
    fc_set_u16(ACTOR+PC_ACTOR_HEALTH,75);
    fc_publish_injury_effects(ACTOR,0xffff);
    assert(seen.requests==3 && seen.events[seen.count-2]==FC_FX_METHOD_STOP);
}
static void cancellation(void) {
    for (unsigned mode=0;mode<=255;mode++) {
        clear();
        uint32_t def=define(0,1,0);
        fc_set_u32(PC_FX_ACTIVE,EFFECT);
        fc_set_u32(EFFECT+PC_FX_DEFINITION,def);
        fc_set_u32(EFFECT+PC_FX_ATTACHMENT,LINK);
        fc_set_u32(LINK+PC_FX_LINK_OWNER,ACTOR);
        fc_set_u8(EFFECT+PC_FX_MODE,mode);
        fc_set_u32(CHILD+PC_FX_DEFINITION,def);
        fc_set_u32(CHILD+PC_FX_ATTACHMENT,LINK);
        fc_set_u32(PC_FX_PROXIMITY,REQUEST);
        fc_set_u8(REQUEST+PC_FX_REQUEST_ID,1);
        fc_set_u32(REQUEST+PC_FX_REQUEST_OWNER,ACTOR);
        fc_set_actor_effect(ACTOR,2,0);
        assert(!seen.count && !fc_get_u8(EFFECT+PC_FX_FLAGS));
        seen.replace=CHILD;
        fc_set_actor_effect(ACTOR,1,0);
        assert(seen.freed==1 && !fc_get_u32(PC_FX_PROXIMITY));
        assert(fc_get_u8(EFFECT+PC_FX_FLAGS)==((mode&4)?FC_FX_DELAY_DONE:FC_FX_REMOVE));
        assert(fc_get_u8(CHILD+PC_FX_FLAGS)==((mode&4)?FC_FX_REMOVE:0));
        fc_set_u8(EFFECT+PC_FX_FLAGS,0);
        fc_set_u8(CHILD+PC_FX_FLAGS,0);
        fc_set_u16(ACTOR+PC_ACTOR_HEALTH,90);
        fc_set_u16(ACTOR+PC_ACTOR_MAX_HEALTH,100);
        fc_publish_injury_effects(ACTOR,0);
        assert(fc_get_u8(EFFECT+PC_FX_FLAGS)==((mode&4)?FC_FX_DELAY_DONE:0));
        assert(!fc_get_u8(CHILD+PC_FX_FLAGS));
        fc_set_actor_effect(ACTOR,1,1);
        assert(seen.requests==1 && seen.actors[0]==ACTOR && !seen.banks[0] && seen.requested[0]==1);
    }
}

static void proximity(void) {
    clear();
    define(0,1,0);
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_set_u32(PC_FX_PROXIMITY,REQUEST);
    fc_set_u8(REQUEST+PC_FX_REQUEST_ID,1);
    fc_set_u32(REQUEST+PC_FX_REQUEST_OVERRIDES,PLACEMENT);
    fc_set_u8(PLACEMENT+73,4);
    fc_set_u32(PLACEMENT+16,0x50000);
    fc_update_proximity();
    assert(seen.attached==1 && seen.spawned[4]);
    assert(fc_get_u8(REQUEST+PC_FX_REQUEST_FLAGS)==1 && fc_get_u32(LINK+PC_FX_LINK_REQUEST)==REQUEST);
    fc_set_u32(PC_FX_ACTIVE,EFFECT);
    fc_set_u32(EFFECT+PC_FX_ATTACHMENT,LINK);
    fc_set_u32(EFFECT+PC_FX_NEXT,CHILD);
    fc_set_u32(CHILD+PC_FX_ATTACHMENT,LINK);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_update_proximity();
    assert(!fc_get_u8(REQUEST+PC_FX_REQUEST_FLAGS) && !fc_get_u32(PC_FX_ACTIVE));
    assert(seen.events[seen.count-3]==EFFECT && seen.events[seen.count-1]==CHILD);
    fc_set_u32(REQUEST+PC_FX_REQUEST_OWNER,ACTOR);
    fc_set_u32(REQUEST+PC_FX_REQUEST_OWNER_ID,9);
    fc_update_proximity();
    assert(seen.freed==1 && !fc_get_u32(PC_FX_PROXIMITY));
}
int main(void) {
    assert(fc_test_world_begin());
    classification();
    timer();
    injury();
    cancellation();
    proximity();
    fc_game_storage_end();
    return 0;
}
