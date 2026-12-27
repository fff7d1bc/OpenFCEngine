#include "targeting.h"
#include "native_lock.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "math/native_math.h"
#include "math/native_integer.h"
#include "platform/records.h"

/* Weapons use the ground plane. The aim vector comes from the turret on
   the player and from the body on all other actors. Distance and angular
   cutoff use signed 16.16 units. The square is only a quick rejection. */
uint32_t fc_target_distance(uint32_t source,uint32_t target,uint32_t radius,uint32_t cutoff) {
    uint32_t dx=fc_get_u32(target+PC_ACTOR_X)-fc_get_u32(source+PC_ACTOR_X);
    if (fc_lock_axis(dx,radius)) return UINT32_MAX;
    uint32_t dz=fc_get_u32(target+PC_ACTOR_Z)-fc_get_u32(source+PC_ACTOR_Z);
    if (fc_lock_axis(dz,radius)) return UINT32_MAX;
    uint32_t distance=fc_root_q16(fc_fixed_product(dx,dx)+fc_fixed_product(dz,dz));
    if (!fc_lock_less(distance,radius)) return UINT32_MAX;
    if (fc_lock_facing(distance,cutoff)!=FC_LOCK_TEST_DIRECTION) return distance;
    enum { BODY_FORWARD=0x78, PLAYER_AIM=0xa0 };
    uint32_t facing=source+(fc_get_u8(source+PC_ACTOR_CLASS)==FC_CLASS_PLAYER?PLAYER_AIM:BODY_FORWARD);
    FcLockProjection view=fc_lock_project(distance,dx,dz,fc_get_u32(facing),fc_get_u32(facing+8));
    return fc_lock_less(view.projection,cutoff)?UINT32_MAX:distance;
}

static uint32_t count(void) { return fc_get_u32(PC_ACTIVE_COUNT); }
static uint32_t item(uint32_t i) { return fc_get_u32(PC_ACTIVE_SLOTS+4*i); }
static uint32_t team(uint32_t actor) { return fc_get_u8(actor+PC_ACTOR_TEAM); }
static uint32_t identity(uint32_t actor) { return fc_get_u32(actor+PC_ACTOR_ID); }
static uint32_t flags(uint32_t actor) { return fc_get_u32(actor+PC_ACTOR_FLAGS); }
static uint32_t candidate(uint32_t source,uint32_t target,uint32_t index,uint32_t best,
                          uint32_t radius,uint32_t cutoff,uint32_t side,uint32_t bits) {
    (void)index; (void)best; (void)side; (void)bits;
    return fc_target_distance(source,target,radius,cutoff);
}

uint32_t fc_nearest_target(uint32_t source,uint32_t exclude,uint32_t radius,uint32_t cutoff) {
    static const FcLockList list={count,item,team,identity,flags,candidate};
    return fc_scan_locks(&list,source,exclude,radius,cutoff).winner;
}

void fc_acquire_target(uint32_t actor,uint8_t automatic) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t current=fc_get_u32(player+PC_PLAYER_TARGET);
    FcLockCycle cycle=fc_lock_cycle(automatic,current);
    if (cycle.remember_current) fc_set_u32(player+PC_PLAYER_EXCLUDE,current);
    uint32_t exclude=fc_get_u32(player+PC_PLAYER_EXCLUDE);
    uint32_t best=fc_nearest_target(actor,exclude,FC_LOCK_RADIUS,FC_LOCK_PICK);
    if (!best) return;
    fc_set_u32(player+PC_PLAYER_TARGET,best);
    fc_set_u32(player+PC_PLAYER_TARGET_ID,identity(best));
    if (cycle.clear_on_success) fc_set_u32(player+PC_PLAYER_EXCLUDE,0);
}

static FcLockIdentity retained_identity(uint32_t player,uint32_t target) {
    return (FcLockIdentity){identity(target),fc_get_u32(player+PC_PLAYER_TARGET_ID)};
}
static uint32_t retained_range(uint32_t actor,uint32_t player,uint32_t target) {
    (void)player;
    return fc_target_distance(actor,target,FC_LOCK_RADIUS,FC_LOCK_KEEP);
}

void fc_tick_target(uint32_t actor,uint32_t delta) {
    static const FcLockProbe probe={flags,retained_identity,retained_range};
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    for (unsigned i=0;i<FC_WEAPON_SLOTS;i++) {
        uint32_t timer=pc_weapon_cooldown(player,i);
        FcCooldownStep step=fc_cooldown_step(fc_get_u32(timer),delta);
        if (step.advance) fc_set_u32(timer,step.clamp?0:step.remainder);
    }
    uint32_t target=fc_get_u32(player+PC_PLAYER_TARGET);
    /* If the slot is reused or leaves the cone, retain the previous ID
       and exclusion until the next search. */
    if (fc_lock_expired(&probe,actor,player,target)) fc_set_u32(player+PC_PLAYER_TARGET,0);
}
