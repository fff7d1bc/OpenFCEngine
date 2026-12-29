/* Exercise the full emitter lifetime on real arena records. */
#include "record_setup.h"
#include "terrain_queries.h"
#include "rendering/effects/particles.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/rewrite_cloud_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/physics/floor.h"
#include "mission_pool.h"
#include "platform/records.h"
#include "random_check.h"
#include <assert.h>

enum { DEF=TEST_RECORD(0x5000), LINK=TEST_RECORD(0x5400), ACTOR=TEST_RECORD(0x5800) };
static unsigned impacts,floors;
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target;
    assert(message.actor==ACTOR && message.impact->kind==1);
    impacts+=message.impact->amount;
    return 0;
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(!normal && !material && !support && point);
    ++floors;
    return 200;
}

static void bind(uint32_t owner) {
    assert(owner);
    fc_set_u32(owner+PC_FX_DEFINITION,DEF);
    fc_set_u32(owner+PC_FX_ATTACHMENT,LINK);
    fc_set_u32(LINK+4,ACTOR);
    fc_set_u16(LINK+PC_FX_LINK_COUNT,1);
    fc_set_u16(LINK+PC_FX_LINK_RETAINED,1);
    fc_set_u16(LINK+60,256);
}

static void glow(void) {
    fc_set_u8(DEF+PC_FX_DEF_KIND,FC_EFFECT_GLOW);
    fc_set_u32(DEF+32,65536);
    fc_set_u16(DEF+46,27);
    fc_set_u16(DEF+52,30);
    fc_set_u16(DEF+58,4096);
    fc_set_u16(DEF+60,15);
    fc_set_u8(DEF+62,200);
    fc_set_u8(DEF+65,120);
    fc_set_u8(DEF+68,19);
    fc_set_u8(DEF+71,4);
    fc_set_u8(DEF+86,1);
    uint32_t owner=fc_create_glow(DEF);
    bind(owner);
    assert(fc_glow_effect((FcEffectMessage){.owner=owner,.method=0})==1);
    assert(fc_get_u16(owner+PC_FX_FINAL_TIMER)==300 && fc_get_u16(owner+PC_FX_WIDTH)==30);
    assert(fc_get_u8(owner+121)==200 && (int16_t)fc_get_u16(owner+128)==-80);
    assert(fc_get_u8(owner+125)==19 && !fc_get_u16(owner+134));
    fc_tick_glows(owner,300);
    assert(fc_get_u8(owner+121)==120 && fc_get_u16(owner+128)==80);
    fc_set_u8(owner+PC_FX_FLAGS,FC_FX_DEFER);
    fc_tick_glows(owner,300);
    assert(fc_get_u8(owner+121)==120);
    fc_set_u8(owner+PC_FX_FLAGS,0);
    fc_tick_glows(owner,300);
    assert(fc_get_u8(owner+121)==200 && (int16_t)fc_get_u16(owner+128)==-80);
    fc_glow_effect((FcEffectMessage){.owner=owner,.method=9});
    assert(impacts==27);
    fc_glow_effect((FcEffectMessage){.owner=owner,.method=10});
    assert(!fc_get_u16(LINK+PC_FX_LINK_COUNT) && !fc_get_u16(LINK+PC_FX_LINK_RETAINED));
}

static void clouds(void) {
    memset(fc_game_pointer(DEF),0,100);
    fc_set_u8(DEF+PC_FX_DEF_KIND,FC_EFFECT_CLOUD);
    fc_set_u8(DEF+PC_FX_DEF_REPEATS,FC_FX_NO_REPEAT);
    fc_set_u16(DEF+52,2);
    assert(!fc_create_cloud(DEF));
    fc_set_u16(DEF+54,4);
    fc_set_u16(DEF+56,65535);
    fc_set_u8(DEF+80,9);
    fc_set_u8(DEF+81,100);
    fc_set_u8(DEF+82,50);
    fc_set_u8(DEF+83,20);
    fc_set_u16(DEF+88,4096);
    fc_set_u8(DEF+90,1);
    uint32_t owner=fc_create_cloud(DEF);
    bind(owner);
    assert(fc_get_u32(owner+PC_CLOUD_CACHE));
    assert(fc_get_u8(owner+PC_CLOUD_SIZE)==7);
    assert(fc_get_u16(owner+PC_CLOUD_RED_RATE)==170);
    assert(fc_cloud_effect((FcEffectMessage){.owner=owner,.method=0}));
    assert(fc_get_u32(PC_CLOUD_TOTAL)==2 && fc_get_u16(owner+PC_CLOUD_COUNT)==2);
    FcRandomState before=fc_random_snapshot();
    assert(fc_cloud_effect((FcEffectMessage){.owner=owner,.method=1}));
    assert(random_matches(&before));
    assert(fc_get_u32(PC_CLOUD_TOTAL)==4 && fc_get_u16(owner+PC_CLOUD_COUNT)==4);
    uint32_t first=fc_get_u32(owner+PC_CLOUD_ACTIVE),second=fc_get_u32(first);
    uint32_t third=fc_get_u32(second),last=fc_get_u32(third);
    fc_set_u32(PC_CLOUD_FRAME,0);
    fc_tick_clouds(owner,30);
    assert(fc_get_u8(first+PC_CELL_BLUE)==0 && fc_get_u8(first+PC_CELL_GREEN)==2);
    assert(fc_get_u8(second+PC_CELL_BLUE)==20);
    fc_set_u8(owner+PC_CLOUD_DRAW,1);
    fc_set_u16(first+PC_CELL_VY,-10);
    fc_set_u16(second+PC_CELL_AGE_SIZE,1);
    fc_set_u16(last+PC_CELL_AGE_SIZE,1);
    fc_tick_clouds(owner,2);
    assert(floors==1 && fc_get_u32(PC_CLOUD_TOTAL)==1 && fc_get_u16(owner+PC_CLOUD_COUNT)==1);
    assert(fc_get_u32(owner+PC_CLOUD_ACTIVE)==third && !fc_get_u32(third));
    assert(fc_get_u32(owner+PC_CLOUD_FREE)==last);
    fc_cloud_effect((FcEffectMessage){.owner=owner,.method=10});
    assert(!fc_get_u32(PC_CLOUD_TOTAL));

    /* A capped emission consumes its free slot before the limit check. */
    fc_set_u16(DEF+54,65535);
    owner=fc_create_cloud(DEF);
    bind(owner);
    assert(!fc_get_u32(owner+PC_CLOUD_CACHE));
    uint32_t head=fc_get_u32(owner+PC_CLOUD_FREE),next=fc_get_u32(head);
    fc_set_u32(PC_CLOUD_TOTAL,700);
    fc_cloud_effect((FcEffectMessage){.owner=owner,.method=0});
    assert(fc_get_u32(owner+PC_CLOUD_FREE)==next && !fc_get_u32(owner+PC_CLOUD_ACTIVE));
    fc_tick_clouds(owner,2);
    assert(fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_REMOVE);
    fc_cloud_effect((FcEffectMessage){.owner=owner,.method=10});
    assert(fc_get_u32(PC_CLOUD_TOTAL)==700);
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    fc_arena_reset();
    fc_test_terrain(fc_floor_height,NULL,NULL,NULL);
    for (unsigned i=0;i<1025;i++) fc_set_u16(0x48b8c8+2*i,i*32);
    for (unsigned i=0;i<3;i++) fc_set_u32(0x48c158+16*i,65536);
    fc_random_seed(1337);
    glow();
    clouds();
    fc_arena_release_pools();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
