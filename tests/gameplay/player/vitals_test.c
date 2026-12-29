#include "player_slots.h"
#include <assert.h>
#define fc_initialize_meter real_initialize_meter
#define fc_reset_meter real_reset_meter
#define fc_update_meter real_update_meter
#define fc_refresh_injury real_refresh_injury
#include "gameplay/player/vitals.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/weapons/ammunition.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "platform/records.h"

static unsigned alarms;
static uint32_t sound_actor;
void fc_sound_event(uint32_t event,uint32_t actor) {
    assert(event==57 && actor==sound_actor);
    ++alarms;
}

static void pickup(uint32_t session,uint32_t actor,uint32_t player) {
    uint32_t first=pc_weapon_definition(0);
    uint32_t ammo=pc_ammo(player,1,FC_AMMO_PRIMARY);
    uint32_t boost=pc_ammo(player,1,FC_AMMO_BOOST);
    fc_set_u32(PC_WEAPON_COUNT,2);
    fc_set_u8(first+PC_WEAPON_ID,9);
    fc_set_u8(pc_weapon_definition(1)+PC_WEAPON_ID,9);
    assert(fc_weapon_definition(9)==first && !fc_weapon_definition(27));
    fc_set_u8(pc_weapon_id(player,1),27);
    fc_set_u16(ammo,3);
    assert(!fc_refill_slot(actor,1,-1) && fc_get_u16(ammo)==3);
    fc_set_u8(pc_weapon_id(player,1),9);
    fc_set_u32(pc_weapon_option(session,1),FC_AMMO_HALF);
    fc_set_u16(pc_variant(first,FC_AMMO_PRIMARY)+PC_VARIANT_CAPACITY,81);
    assert(!fc_refill_slot(actor,1,8) && fc_get_u16(ammo)==11);
    assert(!fc_refill_slot(actor,1,32767) && fc_get_u16(ammo)==32778);
    assert(!fc_refill_slot(actor,1,-1) && fc_get_u16(ammo)==121);
    assert(fc_refill_slot(actor,1,3) && fc_get_u16(ammo)==121);

    fc_set_u16(pc_variant(first,FC_AMMO_BOOST)+PC_VARIANT_CAPACITY,7);
    fc_set_u8(pc_variant(first,FC_AMMO_BOOST)+PC_VARIANT_BURST,5);
    fc_set_u32(first+PC_WEAPON_DESCRIPTOR_A,23);
    fc_set_u32(first+PC_WEAPON_DESCRIPTOR_B,32);
    fc_boost_slot(actor,1);
    assert(fc_get_u16(boost)==10 && fc_get_u8(pc_weapon_burst(player,1))==5);
    assert(fc_get_u32(first+PC_WEAPON_DESCRIPTOR_A)==32);
    fc_set_u16(boost,1);
    fc_set_u8(pc_weapon_burst(player,1),3);
    fc_boost_slot(actor,1);
    assert(fc_get_u16(boost)==10 && fc_get_u8(pc_weapon_burst(player,1))==3);
    assert(fc_get_u32(first+PC_WEAPON_DESCRIPTOR_A)==32);
    assert(fc_get_u32(first+PC_WEAPON_DESCRIPTOR_B)==23);
}

static void meter(uint32_t actor,uint32_t player) {
    uint32_t bar=pc_player_meter(player,1);
    sound_actor=actor;
    fc_test_set_player(1,actor);
    fc_reset_meter(bar);
    fc_set_u8(bar+PC_METER_ALARM,57);
    fc_initialize_meter(bar,60,90);
    assert(fc_get_u32(bar+PC_METER_THRESHOLD)==30);
    assert(fc_get_u8(bar+PC_METER_BAND)==FC_METER_HIGH);
    fc_update_meter(player,1,UINT32_MAX);
    assert(fc_get_u32(bar+PC_METER_CURRENT)==0 && alarms==1);
    assert(fc_get_u8(bar+PC_METER_BAND)==FC_METER_LOW);
    fc_update_meter(player,1,0);
    fc_update_meter(player,1,0);
    assert(fc_get_u8(bar+PC_METER_BAND)==FC_METER_EMPTY && alarms==2);
    fc_update_meter(player,1,30);
    assert(fc_get_u8(bar+PC_METER_BAND)==FC_METER_HIGH && alarms==2);
    fc_initialize_meter(bar,0,0);
    assert(!fc_get_u32(bar+PC_METER_SCALE));
}

static void injury(uint32_t actor) {
    fc_set_u8(actor+PC_ACTOR_BANDS,3);
    fc_set_u16(actor+PC_ACTOR_MAX_HEALTH,100);
    fc_set_u16(actor+PC_ACTOR_HEALTH,80);
    fc_set_u32(actor+PC_ACTOR_FLAGS,1);
    fc_refresh_injury(actor,8);
    assert(fc_get_u32(actor+PC_ACTOR_FLAGS)==1);
    fc_set_u32(pc_impact_aggregate(3),1);
    fc_refresh_injury(actor,75);
    assert(fc_get_u32(actor+PC_ACTOR_FLAGS)==1);
    fc_refresh_injury(actor,74);
    assert(fc_get_u32(actor+PC_ACTOR_FLAGS)==(FC_ACTOR_INJURY_PENDING|1));
    fc_set_u32(actor+PC_ACTOR_FLAGS,1);
    fc_set_u16(actor+PC_ACTOR_HEALTH,UINT16_MAX);
    fc_refresh_injury(actor,80);
    assert(fc_get_u32(actor+PC_ACTOR_FLAGS)==1);
}

int main(void) {
    assert(fc_game_storage_begin());
    uint32_t session=fc_game_allocate(4096);
    uint32_t actor=fc_game_allocate(1024);
    uint32_t player=fc_game_allocate(1024);
    assert(session && actor && player);
    fc_set_u32(PC_SESSION,session);
    fc_set_u32(actor+PC_ACTOR_PLAYER,player);
    fc_set_u8(player+PC_PLAYER_INDEX,1);
    pickup(session,actor,player);
    meter(actor,player);
    injury(actor);
    fc_game_storage_end();
    return 0;
}
