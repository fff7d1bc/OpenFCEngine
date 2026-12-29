/* Each visit allocates fresh area and ribbon records. Model and terrain
   projection storage must stay borrowed throughout dome teardown. */
#include "record_setup.h"
#include "gameplay/weapons/loadout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "dome_queries.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "record_pool_queries.h"
#include "mission_pool.h"
#include "platform/records.h"
#include <assert.h>

enum { ACTOR=TEST_RECORD(0x5000), OTHER=TEST_RECORD(0x6000), PLAYER=TEST_RECORD(0x7000), SESSION=TEST_RECORD(0x8000) };

void fc_begin_area_weapons(void);
void fc_end_area_weapons(void);
void fc_test_sweep_area_weapons(void);
uint32_t fc_test_reserve_pulse(uint32_t actor,unsigned slot);

void fc_release_dome(uint32_t dome) { fc_check_release_dome(dome); }

static void record_lists(void) {
    assert(!fc_create_record_pool(PC_BOLT_POOL,72,0));
    assert(fc_create_record_pool(PC_BOLT_POOL,72,1));
    uint32_t first=fc_take_record(PC_BOLT_POOL);
    assert(first && !fc_take_record(PC_BOLT_POOL));
    fc_return_record(PC_BOLT_POOL,0,first);
    assert(fc_take_record(PC_BOLT_POOL)==first);
    fc_release_record_pool(PC_BOLT_POOL);
    fc_release_record_pool(PC_BOLT_POOL);

    uint32_t a=fc_take_record(PC_AREA_CHAINS),b=fc_take_record(PC_AREA_CHAINS);
    uint32_t c=fc_take_record(PC_AREA_CHAINS);
    assert(b==a+PC_AREA_CHAIN_BYTES && c==b+PC_AREA_CHAIN_BYTES);
    fc_set_u8(b+PC_CHAIN_FLAGS,FC_AREA_RELEASE);
    fc_set_u8(c+PC_CHAIN_FLAGS,FC_AREA_RELEASE);
    fc_set_u32(a+PC_AREA_RECIPIENT,ACTOR);
    fc_set_u32(a+PC_AREA_RECIPIENT_ID,19);
    fc_set_u32(a+PC_AREA_SOURCE,ACTOR);
    fc_set_u32(a+PC_AREA_SOURCE_ID,18);
    uint32_t point=fc_take_record(PC_AREA_POINTS);
    fc_set_u8(point+PC_POINT_FLAGS,FC_AREA_RELEASE);
    fc_test_sweep_area_weapons();
    assert(!fc_get_u32(PC_AREA_POINTS+PC_RECORD_ACTIVE));
    assert(fc_get_u32(PC_AREA_CHAINS+PC_RECORD_ACTIVE)==a);
    assert(!fc_get_u32(a+PC_AREA_NEXT));
    assert(fc_get_u32(a+PC_AREA_RECIPIENT)==ACTOR && !fc_get_u32(a+PC_AREA_SOURCE));
    assert(fc_get_u32(a+PC_AREA_SOURCE_ID)==18);
    assert(fc_take_record(PC_AREA_CHAINS)==b);
    assert(fc_take_record(PC_AREA_CHAINS)==c);
    fc_return_record(PC_AREA_CHAINS,c,b);
    assert(fc_get_u32(c+PC_AREA_NEXT)==a);
}

static void mesh(void) {
    fc_set_u32(PC_TERRAIN_POINTS,TEST_RECORD(0x9000));
    fc_set_u32(0x511c04,TEST_RECORD(0x9800));
    uint32_t dome=fc_check_create_dome(256,FC_DOME_HALF_COLUMN_STEPS|FC_DOME_SHAPED);
    assert(dome && fc_get_u16(dome+PC_DOME_VERTEX_COUNT)==13 && fc_get_u16(dome+PC_DOME_FACE_COUNT)==8);
    assert(fc_get_u8(dome+PC_DOME_COLUMN_STEPS)==2 && fc_get_u8(dome+PC_DOME_ROW_STEPS)==2);
    assert(fc_get_u32(dome+PC_DOME_POINTS)==TEST_RECORD(0x9000) && fc_get_u32(dome+PC_DOME_MASKS)==TEST_RECORD(0x9800));
    uint32_t vertices=fc_get_u32(dome+PC_DOME_VERTICES);
    assert(fc_get_u16(vertices+2)==2048);
    assert(fc_get_u16(vertices+10)==1536 && fc_get_u16(vertices+12)==1024);
    uint32_t faces=fc_get_u32(dome+PC_DOME_FACES);
    const uint8_t apex[]={3,0,1,2},quad[]={4,1,4,5,2},last[]={4,8,11,12,9};
    assert(!memcmp(fc_game_pointer(faces),apex,sizeof apex));
    assert(!memcmp(fc_game_pointer(faces+10),quad,sizeof quad));
    assert(!memcmp(fc_game_pointer(faces+35),last,sizeof last));
    fc_release_dome(dome);
    assert(!fc_check_create_dome(1,0));
}

static void weapons(unsigned side) {
    memset(fc_game_pointer(PLAYER),0xff,256);
    fc_set_u8(PLAYER+PC_PLAYER_INDEX,side);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(pc_weapon_option(SESSION,0),FC_AMMO_QUARTER);
    fc_set_u32(pc_weapon_option(SESSION,1),FC_AMMO_LIMIT);
    fc_set_u32(PC_WEAPON_COUNT,3);
    for (unsigned i=0;i<3;i++) {
        uint32_t row=pc_weapon_definition(i);
        fc_set_u8(row,3-i);
        fc_set_u8(pc_weapon_id(PLAYER,i),i+1);
        uint32_t primary=pc_variant(row,FC_AMMO_PRIMARY);
        uint32_t boost=pc_variant(row,FC_AMMO_BOOST);
        fc_set_u16(primary+PC_VARIANT_START,12+4*i);
        fc_set_u16(boost+PC_VARIANT_START,i==1 ? -5 : 6);
        fc_set_u8(primary+PC_VARIANT_FLAGS,i==2 ? 4 : 0);
        fc_set_u8(primary+PC_VARIANT_BURST,7+i);
        fc_set_u8(primary+PC_VARIANT_KIND,i==1 ? 13 : 1);
    }
    assert(fc_load_player_ammo(ACTOR).ok);
    assert(fc_get_u16(pc_ammo(PLAYER,0,FC_AMMO_PRIMARY))==(side ? 9999 : 25));
    assert((int16_t)fc_get_u16(pc_ammo(PLAYER,1,FC_AMMO_BOOST))==(side ? 9999 : -7));
    assert(fc_get_u8(pc_weapon_burst(PLAYER,0))==9 && !fc_get_u32(pc_weapon_cooldown(PLAYER,2)));
    assert(!fc_get_u8(PLAYER+PC_WEAPON_LATCH) && !fc_get_u32(PLAYER+PC_WEAPON_PENDING));
    assert(!fc_get_u32(PLAYER+PC_PLAYER_TARGET) && fc_get_u32(PLAYER+PC_PLAYER_TARGET_ID)==UINT32_MAX);
    assert(!fc_get_u32(PLAYER+PC_PLAYER_EXCLUDE));

    uint32_t pulse=fc_get_u32(PC_PULSE_SLOTS);
    assert(fc_get_u32(pulse+PC_PULSE_OWNER)==ACTOR && fc_get_u32(pulse+PC_PULSE_OWNER_ID)==19);
    assert(fc_get_u16(pulse+PC_PULSE_GOAL)==114 && fc_get_u32(pulse+PC_PULSE_WEAPON_SLOT)==1);
    assert(fc_get_u8(pulse+PC_PULSE_COLOR+2)==(side ? 96 : 64));
    for (unsigned i=0;i<PC_PULSE_ENDPOINT_COUNT;i++) {
        uint32_t end=pulse+PC_PULSE_ENDPOINTS+i*PC_ENDPOINT_BYTES;
        assert(fc_get_u32(end+PC_ENDPOINT_DZ)==65536 && fc_get_u8(end+PC_ENDPOINT_TURN)==1);
        assert(!fc_get_u32(end+PC_ENDPOINT_DEADLINE) && !fc_get_u8(end+PC_ENDPOINT_FLAGS));
    }
    uint32_t another=fc_test_reserve_pulse(OTHER,0);
    assert(another && fc_get_u8(another+PC_PULSE_COLOR)==96);
    assert(fc_get_u8(fc_get_u32(another+PC_PULSE_DOME)+PC_DOME_FLAGS)==13);
    assert(fc_test_reserve_pulse(OTHER,0) && fc_test_reserve_pulse(OTHER,0));
    assert(!fc_test_reserve_pulse(OTHER,0));
    fc_set_u8(pc_weapon_id(PLAYER,0),255);
    FcAmmoLoad missing=fc_load_player_ammo(ACTOR);
    assert(!missing.ok && missing.side==side && missing.id==255);
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    for (unsigned i=0;i<=1024;i++) fc_set_u16(0x48b8c8+2*i,i*32);
    fc_set_u32(ACTOR+PC_ACTOR_ID,19);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u8(ACTOR+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u16(ACTOR+PC_AREA_ACTOR_RADIUS,57);
    for (unsigned side=0;side<2;side++) {
        fc_arena_reset();
        fc_begin_area_weapons();
        assert(!fc_get_u32(PC_PULSE_SLOTS));
        record_lists();
        mesh();
        weapons(side);
        fc_end_area_weapons();
        assert(!fc_get_u32(PC_AREA_CHAINS) && !fc_get_u32(PC_AREA_POINTS));
        fc_arena_release_pools();
    }
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
