/* Exercise every data-only Cact setup class and the shared Csfx format. */
#include "record_setup.h"
#include "actor_setup.h"
#include "resources/effect_catalogue.h"
#include "mission_pool.h"
#include "resources/descriptor_list.h"
#include "resources/game_stream.h"
#include "platform/records.h"
#include "gameplay/actors/rewrite_props.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/missions/native_missionlife.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/physics/floor.h"
#include "terrain_queries.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "sprite_queries.h"
#include "random_check.h"
#include <assert.h>

static unsigned props,sprites;
uint32_t trap_find_descriptor(uint32_t tag,uint32_t id) {
    return fc_find_descriptor(tag,id);
}
uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    assert(point[0]==256 && point[2]==-768u && rank==1);
    return 1024;
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(point[0]==4 && point[2]==8 && !normal && !material && !support);
    return 600;
}
int fc_create_mission_prop(uint32_t definition,uint32_t model) {
    assert(fc_get_u8(definition+4)==96 && model==TEST_RECORD(0x7000));
    props++;
    return 1;
}
void fc_insert_permanent_sprite(uint32_t definition) {
    assert(fc_get_u8(definition+4)==97);
    sprites++;
}

static uint32_t record(uint32_t type,uint32_t bytes) {
    uint32_t item=fc_pool_alloc(48+bytes,2);
    assert(item);
    memset(fc_game_pointer(item),0,48+bytes);
    fc_set_u32(item,item+48);
    fc_set_u32(item+PC_RESOURCE_TAG,type);
    fc_set_u32(item+PC_RESOURCE_ID,9);
    fc_set_u32(item+32,bytes);
    return item;
}

static FcActorResource actor(uint8_t kind,unsigned bytes,unsigned count) {
    uint32_t span=8+bytes;
    uint32_t item=record(MS_CACT,span+12+8*count),header=item+48,links=header+span;
    fc_set_u32(header,0x74414354);
    fc_set_u32(header+4,span);
    fc_set_u32(header+8,9);
    fc_set_u8(header+12,kind);
    fc_set_u32(links,0x6152534c);
    fc_set_u32(links+4,12+8*count);
    fc_set_u32(links+8,9);
    if (count) {
        fc_set_u32(links+12,MS_COBJ);
        fc_set_u32(links+16,9);
    }
    FcActorResource actor;
    assert(fc_read_actor_resource(item,&actor));
    assert(actor.definition==header+8 && actor.count==count && actor.bytes==bytes);
    return actor;
}

static int load(FcActorResource actor) {
    return fc_load_actor_data(&actor,fc_cact_setup_index(fc_get_u8(actor.definition+4)));
}

static void region(void) {
    FcActorResource zone=actor(95,32,0);
    uint32_t data=zone.definition;
    fc_set_u32(zone.item+36,123);
    fc_set_u32(data+8,256);
    fc_set_u32(data+16,-768u);
    fc_set_u8(data+26,3);
    fc_set_u16(data+20,17);
    fc_set_u16(data+22,-9);
    fc_set_u16(data+24,6);
    FcRandomState expected=fc_random_snapshot();
    unsigned delay=fc_draw(&expected.stream[0]).value&255;
    assert(load(zone));
    uint32_t live=fc_get_u32(PC_REGION_HEAD);
    assert(fc_get_u32(live+PC_REGION_SCRIPT)==123 && fc_get_u16(live+PC_REGION_DELAY)==delay);
    assert(random_matches(&expected));
    assert(fc_get_u16(live+PC_REGION_X)==1 && fc_get_u16(live+PC_REGION_Y)==4);
    assert((int16_t)fc_get_u16(live+PC_REGION_Z)==-3);
    assert((int16_t)fc_get_u16(live+PC_REGION_HALF_X)==-4);
    assert(fc_get_u16(live+PC_REGION_HALF_Y)==3 && fc_get_u16(live+PC_REGION_HALF_Z)==8);
    fc_pool_free(live);
}

static void weapons(uint32_t model) {
    FcActorResource fire=actor(98,52,4);
    uint32_t source=fire.definition+20;
    fc_set_u16(source+PC_FIRE_REST_TICKS,-3);
    fc_set_u16(source+PC_FIRE_SHOT_TICKS,4);
    fc_set_u16(source+PC_SHOT_PREDICTION_RATE,901);
    fc_set_u16(source+PC_SHOT_ACCELERATION,-301);
    fc_set_u16(source+PC_SHOT_MINE_LIFETIME,2);
    assert(load(fire));
    uint32_t row=pc_fire_config(0);
    assert(fc_get_u32(PC_CADENCE_CONFIG_COUNT)==1);
    assert((int16_t)fc_get_u16(row+PC_FIRE_REST_TICKS)==-56 && fc_get_u16(row+PC_FIRE_SHOT_TICKS)==75);
    assert(fc_get_u16(row+PC_SHOT_PREDICTION_RATE)==3);
    assert((int16_t)fc_get_u16(row+PC_SHOT_ACCELERATION)==-256);
    assert(fc_get_u16(row+PC_SHOT_MINE_LIFETIME)==37 && fc_get_u32(row+PC_FIRE_DESCRIPTORS)==model);
    for (unsigned i=0;i<8;i++) {
        FcActorResource weapon=actor(99,88,4);
        uint32_t base=weapon.definition+20;
        fc_set_u8(base,i+1);
        fc_set_u16(pc_variant(base,FC_AMMO_PRIMARY)+PC_VARIANT_RELOAD,4);
        fc_set_u16(pc_variant(base,FC_AMMO_BOOST)+PC_VARIANT_INTERVAL,8);
        assert(load(weapon));
    }
    assert(fc_get_u32(PC_WEAPON_COUNT)==6);
    row=pc_weapon_definition(5);
    assert(fc_get_u8(row)==6 && fc_get_u32(row+PC_WEAPON_DESCRIPTOR_A)==model);
    assert(fc_get_u16(pc_variant(row,FC_AMMO_PRIMARY)+PC_VARIANT_RELOAD)==75);
    assert(fc_get_u16(pc_variant(row,FC_AMMO_BOOST)+PC_VARIANT_INTERVAL)==150);
}

static void effects(void) {
    static const unsigned sizes[]={88,76,88,76,48,84,88,96};
    for (unsigned i=0;i<8;i++) {
        FcActorResource effect=actor(87+i,sizes[i],0);
        fc_set_u8(effect.definition+20,i);
        fc_set_u8(effect.definition+24,24);
        fc_set_u16(effect.definition+40,1);
        fc_set_u16(effect.definition+42,3);
        assert(load(effect));
        if (i==4) {
            assert(fc_get_u8(fc_get_u32(PC_FX_AGGREGATES+4*i))==24);
        } else {
            uint32_t copy=fc_get_u32(PC_FX_DEFINITIONS+4*i);
            assert(fc_get_u8(copy+4)==87+i && fc_get_u16(copy+40)==UINT16_MAX && !fc_get_u16(copy+42));
        }
    }
    uint32_t slot=PC_FX_DEFINITIONS+4*3,original=0;
    for (unsigned i=0;i<2;i++) {
        FcActorResource effect=actor(90,76,0);
        fc_set_u32(effect.definition+8,4);
        fc_set_u32(effect.definition+16,8);
        fc_set_u8(effect.definition+20,3);
        fc_set_u8(effect.definition+50,1);
        fc_set_u16(effect.definition+28,2);
        assert(load(effect));
        if (!i) original=fc_get_u32(slot);
        assert(fc_get_u32(slot)==original);
    }
    uint32_t request=fc_get_u32(PC_FX_PROXIMITY);
    for (unsigned i=0;i<2;i++) {
        assert(fc_get_u8(request+PC_FX_REQUEST_ID)==3);
        uint32_t placement=fc_get_u32(request+PC_FX_REQUEST_OVERRIDES);
        assert(fc_get_u32(placement+16)==4 && fc_get_u32(placement+20)==600 && fc_get_u32(placement+24)==40);
        request=fc_get_u32(request+PC_FX_REQUEST_NEXT);
    }
    assert(!request);

    uint32_t batch=record(MS_CSFX,32+84),context=batch+48,entry=context+32;
    fc_set_u32(context+4,32);
    fc_set_u8(context+12,86);
    fc_set_u32(context+28,1);
    fc_set_u32(entry+4,84);
    fc_set_u8(entry+12,90);
    fc_set_u8(entry+28,3);
    fc_set_u8(fc_effect_control(3,1),127);
    assert(fc_load_effect_batch(batch));
    assert(fc_get_u32(slot)==original && fc_get_u32(slot+1024)!=original);
    assert(!fc_get_u8(fc_effect_control(3,1)));
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    fc_arena_reset();
    fc_random_seed(1234);
    fc_test_terrain(fc_floor_height,fc_ranked_floor,NULL,NULL);
    assert(!load(actor(96,36,1)) && !props);
    uint32_t model=record(MS_COBJ,0);
    fc_set_u32(model,TEST_RECORD(0x7000));
    fc_add_descriptor(model);
    assert(load(actor(96,36,1)) && props==1);
    assert(load(actor(97,40,0)) && sprites==1);
    FcActorResource incomplete=actor(97,40,0);
    fc_set_u8(incomplete.definition+21,255);
    assert(!load(incomplete) && sprites==1);
    region();
    weapons(model);
    effects();
    uint32_t invalid=record(MS_CACT,12);
    FcActorResource data;
    assert(!fc_read_actor_resource(invalid,&data));
    fc_pool_free(invalid);
    assert(!fc_load_effect_batch(record(MS_CSFX,13)));
    fc_clear_descriptors();
    fc_arena_release_pools();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
