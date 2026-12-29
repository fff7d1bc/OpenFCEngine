/* Exercise the same active slots and player lock as a live update.
   Distances in this example are in units of 1/256 of a map unit. */
#include "active_slots.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/combat/native_lock.h"
#include "gameplay/combat/targeting.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "platform/records.h"
#include <assert.h>
#include <stdio.h>

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint8_t page[65536];
enum { PILOT=0x500100, PLAYER=0x500200, UNIT=256 };

static uint32_t candidate(uint32_t slot,uint32_t id,uint32_t distance) {
    uint32_t key=0x500300+slot*256;
    fc_test_set_active_slot(slot,key);
    fc_set_u32(key+PC_ACTOR_ID,id);
    fc_set_u8(key+PC_ACTOR_TEAM,1);
    fc_set_u32(key+PC_ACTOR_X,distance*UNIT);
    return key;
}

static uint32_t acquire(uint32_t first,uint32_t second) {
    candidate(0,101,first);
    candidate(1,100,second);
    candidate(2,102,1001);
    fc_set_u8(candidate(3,103,10)+PC_ACTOR_TEAM,0);
    candidate(4,0,10);
    fc_set_u32(candidate(5,105,10)+PC_ACTOR_FLAGS,4);
    uint32_t exclude=candidate(6,106,10);
    uint32_t winner=fc_nearest_target(PILOT,exclude,1000*UNIT,9);
    return winner?fc_get_u32(winner+PC_ACTOR_ID):0;
}

static void acquisition(void) {
    fc_test_set_active_count(7);
    assert(!acquire(1000,1001));
    assert(acquire(999,1000)==101);
    unsigned tied=acquire(500,500);
    unsigned closer=acquire(500,499);
    assert(tied==101 && closer==100);
    printf("Targets 101 then 100, both at 500 -> lock on %u by list order\n",tied);
    printf("Target 100 moves one unit closer -> lock on %u by distance\n",closer);
}

static void cycling(void) {
    fc_test_set_active_count(1);
    uint32_t key=candidate(0,101,300);
    fc_acquire_target(PILOT,FC_LOCK_AUTOMATIC);
    fc_acquire_target(PILOT,FC_LOCK_CYCLE);
    assert(fc_get_u32(PLAYER+PC_PLAYER_TARGET)==key);
    assert(fc_get_u32(PLAYER+PC_PLAYER_EXCLUDE)==key);
    for (unsigned mode=1;mode<=UINT8_MAX;mode++) {
        /* No alternative. A miss preserves the existing exclusion. */
        fc_acquire_target(PILOT,(uint8_t)mode);
        assert(fc_get_u32(PLAYER+PC_PLAYER_EXCLUDE)==key);
        fc_set_u32(PLAYER+PC_PLAYER_TARGET,0);
        fc_acquire_target(PILOT,(uint8_t)mode);
        assert(fc_get_u32(PLAYER+PC_PLAYER_TARGET)==key);
        assert(!fc_get_u32(PLAYER+PC_PLAYER_EXCLUDE));
        fc_acquire_target(PILOT,FC_LOCK_CYCLE);
    }
    fc_set_u32(pc_weapon_cooldown(PLAYER,0),9);
    fc_set_u32(pc_weapon_cooldown(PLAYER,1),UINT32_MAX);
    fc_set_u32(pc_weapon_cooldown(PLAYER,2),0);
    fc_tick_target(PILOT,UINT32_MAX);
    assert(fc_get_u32(pc_weapon_cooldown(PLAYER,0))==10);
    assert(fc_get_u32(pc_weapon_cooldown(PLAYER,1))==UINT32_MAX);
    assert(!fc_get_u32(pc_weapon_cooldown(PLAYER,2)));
}

int main(void) {
    fc_record_pages[PILOT>>16]=(FcRecordPage){page,sizeof page};
    fc_set_u32(PILOT+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u8(PILOT+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u32(PILOT+0xa0,65536);
    acquisition();
    cycling();
}
