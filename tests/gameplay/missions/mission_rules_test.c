/* Each visit starts with empty effect lists. The closing callback
   still observes other active buckets during its last notification. */
#include "player_slots.h"
#include "record_setup.h"
#include "gameplay/missions/mission_rules.h"
#include "projectile_events.h"
#include "region_queries.h"
#include "script_queries.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/combat/damage.h"
#include "gameplay/player/vitals.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "gameplay/weapons/ammunition.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "dome_queries.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_lifetime.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "record_pool_queries.h"
#include "mission_pool.h"
#include "platform/records.h"
#include <assert.h>

enum { ACTOR=TEST_RECORD(0x5000),TARGET=TEST_RECORD(0x5200),GRAPH=TEST_RECORD(0x5400),RULE=TEST_RECORD(0x5600),REGION=TEST_RECORD(0x5800) };
static unsigned events,damage,health,queries;
static uint32_t owners[3];

void fc_release_dome(uint32_t dome) {
    assert(events++==4 && dome==TARGET);
    assert(!fc_get_u32(PC_AREA_POINTS) && !fc_get_u32(PC_AREA_CHAINS));
    assert(!fc_get_u32(PC_BOLT_POOL));
}
void fc_initialize_meter(uint32_t meter,uint32_t current,uint32_t limit) {
    assert(meter==GRAPH+PC_PLAYER_METERS && current==500 && limit==500);
    health++;
}
void fc_refresh_injury(uint32_t actor,int32_t previous) {
    assert(actor==ACTOR && previous==100);
    health++;
}

uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message) {
    assert(events>=1 && events<=3 && message.owner==owners[events-1]);
    assert(handler==FC_FX_STRAND && message.method==FC_FX_METHOD_RELEASE);
    assert(fc_get_u32(PC_FX_NEWEST)==owners[2]);
    assert(fc_get_u32(pc_fx_bucket(0))==(events==3?0:owners[0]));
    assert(fc_get_u32(pc_fx_bucket(2))==(events==3?0:owners[1]));
    fc_pool_free(message.owner);
    events++;
    return 0;
}

static void area_damage(uint32_t shell,uint32_t amount,uint32_t radius,uint32_t source) {
    assert(shell==ACTOR && fc_get_u32(shell+80)==100 && amount==UINT32_MAX && radius==50 && source==17);
    damage++;
}

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    if (message.method==12) {
        assert(message.actor==ACTOR);
        return message.argument*3;
    }
    assert(message.actor==TARGET && message.argument==ACTOR && message.extra==901);
    if (!queries++) {
        assert(message.method==FC_ACTOR_QUERY_METHOD && target==0);
        fc_set_u32(TARGET+PC_ACTOR_METHOD,1);
        return 1;
    }
    assert(message.method==FC_HIT_CONTACT && target==1);
    return 0;
}

static void effect_visit(void) {
    events=0;
    fc_arena_reset();
    fc_set_u32(PC_FX_MODES+4*(FC_EFFECT_SLOTS-1),0x12345678);
    fc_begin_effects();
    assert(!events++ && fc_get_u32(PC_AREA_POINTS) && fc_get_u32(PC_AREA_CHAINS));
    assert(!fc_get_u32(PC_PULSE_SLOTS) && fc_get_u16(PC_AREA_LAST)==UINT16_MAX);
    uint32_t pulse=fc_pool_alloc(PC_PULSE_BYTES,2);
    fc_set_u32(pulse+PC_PULSE_DOME,TARGET);
    fc_set_u32(PC_PULSE_SLOTS,pulse);
    assert(events==1 && fc_get_u32(PC_FX_MODES+4*(FC_EFFECT_SLOTS-1))==0x12345600);
    assert(fc_get_u32(PC_FX_AGGREGATE_POOL));
    for (unsigned i=0;i<3;i++) {
        owners[i]=fc_pool_alloc(104,1);
        fc_set_u32(owners[i]+PC_FX_METHOD,FC_FX_STRAND);
    }
    fc_set_u32(pc_fx_bucket(0),owners[0]);
    fc_set_u32(pc_fx_bucket(2),owners[1]);
    fc_set_u32(PC_FX_NEWEST,owners[2]);
    fc_set_u32(PC_FX_DEFINITIONS+4*(FC_EFFECT_SLOTS-1),fc_pool_alloc(128,2));
    fc_set_u32(PC_FX_AGGREGATES,fc_pool_alloc(48,2));
    uint32_t request=fc_pool_alloc(PC_FX_REQUEST_BYTES,1);
    fc_set_u32(request+PC_FX_REQUEST_OVERRIDES,fc_pool_alloc(76,2));
    fc_set_u32(PC_FX_PROXIMITY,request);
    fc_end_effects();
    assert(events==5 && !fc_get_u32(PC_FX_AGGREGATES) && !fc_get_u32(PC_FX_PROXIMITY));
    assert(!fc_get_u32(PC_FX_DEFINITIONS+4*(FC_EFFECT_SLOTS-1)));
    assert(!fc_get_u32(PC_BOLT_POOL) && !fc_get_u32(PC_FX_NEWEST));
    fc_arena_release_pools();
}

static void commands(void) {
    fc_set_u32(PC_RULE_TABLE,RULE);
    fc_test_rule_uses(1,125,4);
    assert(!fc_get_u32(RULE+20));
    fc_test_rule_uses(1,126,9);
    assert(fc_get_u32(RULE+20)==9);
    fc_set_u32(PC_REGION_HEAD,REGION);
    fc_set_u32(REGION+PC_REGION_ID,999);
    fc_set_u16(REGION+PC_REGION_DELAY,50);
    real_region_message(999,124,0);
    assert(fc_get_u8(REGION+PC_REGION_FLAGS)&FC_REGION_DISABLED);
    real_region_message(999,124,0x100);
    real_region_message(999,124,1);
    assert(!fc_get_u16(REGION+PC_REGION_DELAY) && fc_get_u8(REGION+PC_REGION_PENDING));
    fc_set_u32(PC_GRAPH_COUNT,1);
    fc_set_u32(PC_GRAPH_TABLE,GRAPH);
    fc_set_u16(GRAPH+PC_ROUTE_COUNT,2);
    fc_set_graph_node_flag(0,1,1);
    assert(fc_get_u8(pc_route_node(GRAPH,1))==FC_NODE_CLOSED);
    fc_set_graph_node_flag(0,0,1);
    assert(!fc_get_u8(pc_route_node(GRAPH,1)));
    fc_set_u32(PC_ACTOR_HEAD,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_NEXT,0);
    fc_set_u16(ACTOR+PC_ACTOR_NUMBER,7);
    assert(!fc_test_attribute(8,ACTOR,3));
    assert(fc_test_attribute(7,0,3)==9);
    assert(fc_test_attribute(0,ACTOR,5)==15);
    fc_set_u32(PC_ACTOR_HEAD,0);
    fc_test_set_player(0,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,GRAPH);
    fc_set_u16(ACTOR+PC_ACTOR_MAX_HEALTH,500);
    fc_set_u16(ACTOR+PC_ACTOR_HEALTH,100);
    fc_set_u8(ACTOR+PC_ACTOR_BANDS,1);
    assert(!fc_apply_code(0,0));
    unsigned confirmed=0;
    for (unsigned sequence=1;sequence<256;sequence++) confirmed+=fc_apply_code(sequence,0);
    assert(confirmed==1 && health==2 && fc_get_u16(ACTOR+PC_ACTOR_HEALTH)==500);
}

static void blast(void) {
    fc_test_projectile_events((FcProjectileEvents){.area=area_damage});
    fc_set_u32(ACTOR+PC_ACTOR_X,100);
    fc_set_u32(ACTOR+PC_SPLIT_SOURCE,17);
    fc_set_u16(ACTOR+PC_ACTOR_CONTACT_DAMAGE,UINT16_MAX);
    fc_set_u32(ACTOR+PC_SPLIT_BLAST_RADIUS,50);
    fc_test_split_explosion(ACTOR,0);
    assert(damage==1 && !queries);
    fc_set_u32(ACTOR+PC_SPLIT_BLAST_RADIUS,0);
    fc_set_u32(ACTOR+PC_SPLIT_TARGET,TARGET);
    fc_set_u32(ACTOR+PC_SPLIT_TARGET_ID,100);
    fc_set_u32(TARGET+PC_ACTOR_BOUND_CENTER,0x70000064);
    fc_set_u32(TARGET+PC_ACTOR_BOUND_CENTER+4,0x70000000);
    fc_test_split_explosion(ACTOR,901);
    assert(!queries);
    fc_set_u32(TARGET+PC_ACTOR_ID,100);
    fc_test_split_explosion(ACTOR,901);
    assert(queries==2);
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    effect_visit();
    effect_visit();
    commands();
    blast();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
