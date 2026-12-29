/* Strand generation, deferred release and model lifetime use one real
   arena. Terrain and actor responses are independently observable. */
#include "record_setup.h"
#include "terrain_queries.h"
#include "strand_queries.h"
#include "record_pool_queries.h"
#include "rendering/effects/effect_links.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/floor.h"
#include "platform/records.h"
#include "mission_pool.h"
#include "math/native_rng.h"
#include <assert.h>

enum { FIRST=TEST_RECORD(0x5000),SECOND=TEST_RECORD(0x5400),DEF=TEST_RECORD(0x5800),HEAD=0x4a2ab0 };
void fc_clear_effect_links(void);
static uint32_t hits[4],actors[4],contacts,floors;

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target;
    assert(message.impact && message.impact->kind==8 && contacts<4);
    actors[contacts]=message.actor;
    hits[contacts++]=message.impact->amount;
    return 17;
}

uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    assert(point[0]==128 && point[2]==1024);
    assert(rank==-2 || rank==-1);
    floors++;
    return 44;
}

static void link_lifetime(void) {
    uint32_t link=fc_pool_alloc(76,1);
    assert(link);
    memset(fc_game_pointer(link),0,76);
    fc_set_u32(PC_FX_ATTACHMENTS,link);
    fc_set_u32(link+PC_FX_LINK_OWNER,FIRST);
    fc_set_u32(link+8,31);
    fc_set_u32(link+PC_FX_LINK_SOURCE,FIRST+PC_ACTOR_MODEL);
    fc_set_u16(link+PC_FX_LINK_COUNT,2);
    fc_set_u16(link+PC_FX_LINK_RETAINED,1);
    fc_set_u32(FIRST+PC_ACTOR_ID,31);
    fc_set_u32(FIRST+PC_ACTOR_BOUND_CENTER,100);
    fc_set_u32(FIRST+PC_ACTOR_X,225);
    fc_update_effect_links();
    assert(fc_get_u32(link+PC_FX_LINK_SOURCE)==FIRST+PC_ACTOR_MODEL);
    fc_set_u32(FIRST+PC_ACTOR_ID,32);
    fc_update_effect_links();
    uint32_t copy=fc_get_u32(link+PC_FX_LINK_SOURCE);
    assert(copy && copy!=FIRST+PC_ACTOR_MODEL);
    assert(!memcmp(fc_game_pointer(copy),fc_game_pointer(FIRST+PC_ACTOR_MODEL),76));
    fc_set_u32(FIRST+PC_ACTOR_X,666);
    fc_set_u16(link+PC_FX_LINK_RETAINED,0);
    fc_update_effect_links();
    assert(!fc_get_u32(link+PC_FX_LINK_SOURCE) && fc_get_u32(link+40)==325);
    fc_set_u16(link+PC_FX_LINK_COUNT,0);
    fc_update_effect_links();
    assert(!fc_get_u32(PC_FX_ATTACHMENTS));
    fc_clear_effect_links();
}

static void contacts_and_timing(void) {
    uint32_t head=fc_actor_endpoint(FIRST,0,255,0,16,4);
    uint32_t tail=fc_actor_endpoint(SECOND,0,255,0,24,4);
    fc_set_u8(FIRST+PC_ACTOR_CLASS,2);
    fc_set_u8(SECOND+PC_ACTOR_CLASS,5);
    FcStrandStyle style={4,1,255,96,0,16,0,0,0,0,22,1};
    uint32_t strand=fc_build_strand(head,tail,style);
    assert(strand && fc_get_u32(HEAD)==strand && contacts==2);
    assert(actors[0]==FIRST && hits[0]==1000 && actors[1]==SECOND && hits[1]==22);
    uint32_t row=fc_get_u32(strand+PC_STRAND_ROWS);
    assert(fc_get_u8(row+PC_STRAND_ROW_RGB)==255);
    assert(!fc_get_u32(row+PC_STRAND_ROW_VELOCITIES));
    fc_update_strands(8);
    assert(fc_get_u16(strand+PC_STRAND_FLAGS)&FC_STRAND_ARMED);
    assert(fc_get_u8(row+PC_STRAND_ROW_RGB)==255);
    fc_set_u32(SECOND+PC_ACTOR_ID,1);
    fc_update_strands(8);
    assert(!fc_get_u32(tail) && !fc_get_u32(tail+4));
    assert(fc_get_u16(strand+PC_STRAND_FLAGS)&FC_STRAND_MARKED);
    assert(fc_get_u32(HEAD)==strand);
    fc_update_strands(1);
    assert(!fc_get_u32(HEAD));
}

static void follow_floor(void) {
    uint32_t first[]={128,600,1024},second[]={256,600,2048};
    uint32_t head=fc_fixed_endpoint(first,0,24,0);
    uint32_t tail=fc_fixed_endpoint(second,60,24,8);
    FcStrandStyle style={6,2,48,48,64,512,0x3000,-350,20,1,0,2};
    uint32_t strand=fc_build_strand(head,tail,style);
    assert(strand && floors==2);
    uint32_t row=fc_get_u32(strand+PC_STRAND_ROWS);
    uint32_t points=fc_get_u32(row+PC_STRAND_ROW_POINTS);
    assert(fc_get_u32(row+PC_STRAND_ROW_VELOCITIES));
    assert(fc_get_u32(points+72)==128 && fc_get_u32(points+76)==44 && fc_get_u32(points+80)==1024);
    fc_update_strands(1);
    fc_update_strands(20);
    assert(!fc_get_u16(strand+PC_STRAND_TIMER));
    fc_update_strands(1);
    assert(fc_get_u16(strand+PC_STRAND_TIMER)==20);
    fc_drain_strands();
    assert(!fc_get_u32(HEAD) && (fc_get_u16(strand+PC_STRAND_FLAGS)&FC_STRAND_MARKED));
}

static void replace(void) {
    uint32_t owner=fc_pool_alloc(104,1);
    assert(owner);
    memset(fc_game_pointer(owner),0,104);
    fc_set_u32(owner+PC_FX_DEFINITION,DEF);
    fc_set_u16(DEF+54,8);
    fc_set_u16(DEF+56,1);
    fc_set_u8(DEF+59,42);
    fc_set_u16(DEF+62,1024);
    fc_set_u16(DEF+66,-25);
    fc_set_u16(DEF+74,16);
    FcStrandStyle style=fc_strand_style(DEF);
    assert(style.segments==8 && style.rows==1 && style.red==42 && style.motion==-25);
    FcEffectMessage message={.owner=owner};
    assert(fc_strand_effect(message));
    uint32_t old=fc_get_u32(owner+100);
    assert(old && fc_strand_effect(message));
    uint32_t current=fc_get_u32(owner+100);
    assert(old!=current && (fc_get_u16(old+PC_STRAND_FLAGS)&FC_STRAND_MARKED));
    message.method=FC_FX_METHOD_RELEASE;
    assert(!fc_strand_effect(message));
    fc_update_strands(1);
    assert(!fc_get_u32(HEAD));
}

static void travelling_bolt(void) {
    const uint32_t first[]={0,0,0},last[]={0,0,4096};
    assert(fc_create_record_pool(PC_BOLT_POOL,72,1));
    fc_emit_bolt(16,3,2048,0x765432,first,last);
    uint32_t bolt=fc_get_u32(PC_BOLT_POOL+4);
    assert(bolt && fc_get_u16(bolt+60)==562);
    fc_update_bolts(600);
    assert(fc_get_u32(PC_BOLT_POOL+4)==bolt && fc_get_u16(bolt+58)==0);
    fc_update_bolts(561);
    assert(fc_get_u16(bolt+58)==561);
    fc_update_bolts(1);
    assert(!fc_get_u32(PC_BOLT_POOL+4));
    fc_release_record_pool(PC_BOLT_POOL);
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    fc_random_seed(8106);
    fc_test_terrain(NULL,fc_ranked_floor,NULL,NULL);
    fc_arena_reset();
    fc_reset_strands();
    link_lifetime();
    contacts_and_timing();
    follow_floor();
    replace();
    travelling_bolt();
    fc_arena_release_pools();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
