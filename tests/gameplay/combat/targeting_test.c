#include "active_slots.h"
#include <assert.h>
#include "gameplay/combat/targeting.h"
#include "gameplay/combat/native_lock.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "platform/records.h"

static uint32_t enemy(uint32_t slot,uint32_t id,uint32_t distance) {
    uint32_t actor=fc_game_allocate(512);
    assert(actor);
    fc_test_set_active_slot(slot,actor);
    fc_set_u8(actor+PC_ACTOR_TEAM,1);
    fc_set_u32(actor+PC_ACTOR_ID,id);
    fc_set_u32(actor+PC_ACTOR_X,distance);
    return actor;
}

int main(void) {
    assert(fc_game_storage_begin());
    uint32_t actor=fc_game_allocate(512);
    uint32_t player=fc_game_allocate(512);
    assert(actor && player);
    fc_set_u32(actor+PC_ACTOR_PLAYER,player);
    fc_set_u8(actor+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u32(actor+FC_LOCK_PLAYER_AIM,65536);
    fc_test_set_active_count(2);
    uint32_t a=enemy(0,42,65536);
    uint32_t b=enemy(1,43,65536);
    assert(fc_target_distance(actor,a,65536,0)==UINT32_MAX);
    assert(fc_target_distance(actor,a,65537,FC_LOCK_PICK)==65536);
    fc_acquire_target(actor,FC_LOCK_AUTOMATIC);
    assert(fc_get_u32(player+PC_PLAYER_TARGET)==a);
    fc_acquire_target(actor,FC_LOCK_CYCLE);
    assert(fc_get_u32(player+PC_PLAYER_TARGET)==b);
    assert(fc_get_u32(player+PC_PLAYER_EXCLUDE)==a);
    assert(fc_get_u32(player+PC_PLAYER_TARGET_ID)==43);
    fc_set_u32(b+PC_ACTOR_FLAGS,4);
    fc_set_u32(pc_weapon_cooldown(player,2),9);
    fc_tick_target(actor,7);
    assert(fc_get_u32(pc_weapon_cooldown(player,2))==2);
    assert(fc_get_u32(player+PC_PLAYER_TARGET)==b);
    /* Slot reuse drops the lock even when range, direction and low ID match. */
    fc_set_u32(b+PC_ACTOR_ID,43+65536);
    fc_tick_target(actor,7);
    assert(!fc_get_u32(pc_weapon_cooldown(player,2)));
    assert(!fc_get_u32(player+PC_PLAYER_TARGET));
    assert(fc_get_u32(player+PC_PLAYER_TARGET_ID)==43);
    assert(fc_get_u32(player+PC_PLAYER_EXCLUDE)==a);
    fc_acquire_target(actor,FC_LOCK_AUTOMATIC);
    assert(fc_get_u32(player+PC_PLAYER_TARGET)==a);
    assert(!fc_get_u32(player+PC_PLAYER_EXCLUDE));
    fc_set_u32(actor+FC_LOCK_PLAYER_AIM,0u-65536);
    assert(!fc_nearest_target(actor,0,FC_LOCK_RADIUS,FC_LOCK_PICK));
    assert(fc_nearest_target(actor,0,FC_LOCK_RADIUS,0xffff0000u)==a);
    fc_game_storage_end();
    return 0;
}
