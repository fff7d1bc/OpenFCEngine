/* Weapon rules shared by the standalone tests, the player and the
   independently linked loader, trigger and supply fixtures. */
#ifndef FC_NATIVE_WEAPON_H
#define FC_NATIVE_WEAPON_H
#include <stdint.h>

enum FcWeaponSlot { FC_WEAPON_GUN, FC_WEAPON_HEAVY, FC_WEAPON_SPECIAL, FC_WEAPON_SLOTS };
enum FcAmmoBank { FC_AMMO_PRIMARY, FC_AMMO_BOOST };
enum FcAmmoOption { FC_AMMO_NORMAL, FC_AMMO_QUARTER, FC_AMMO_HALF, FC_AMMO_LIMIT };

typedef struct { uint32_t scaled, increment; } FcSupplyScale;

/* Options apply to the signed starting quantity and to capacity. Negative
   bonuses round down. Keep the sum at 32 bits until the caller stores it. */
static inline FcSupplyScale fc_supply_scale(uint32_t base, unsigned option) {
    if (option==FC_AMMO_LIMIT) return (FcSupplyScale){9999,0};
    if (option!=FC_AMMO_QUARTER && option!=FC_AMMO_HALF)
        return (FcSupplyScale){base,0};
    int32_t value=(int32_t)base;
    int divisor=option==FC_AMMO_HALF ? 2 : 4;
    int32_t bonus=value/divisor - (value<0 && value%divisor!=0);
    return (FcSupplyScale){base+(uint32_t)bonus,(uint32_t)bonus};
}

/* The increment and clamp are separate stores. The narrow subtotal can
   wrap before the comparison, and a negative request skips the addition. */
typedef struct {
    int already_full, add, fill;
    int16_t subtotal;
} FcAmmoRefill;

static inline FcAmmoRefill fc_ammo_refill(int16_t current, int32_t capacity, int32_t amount) {
    if (current>=capacity) return (FcAmmoRefill){.already_full=1};
    if (amount<0) return (FcAmmoRefill){.fill=1};
    int16_t sum=(int16_t)((uint32_t)current+(uint32_t)amount);
    return (FcAmmoRefill){.add=1,.fill=sum>capacity,.subtotal=sum};
}

static inline unsigned fc_award_slots(uint32_t award, enum FcAmmoBank bank) {
    /* Each bank occupies a nibble even on a three-weapon loadout. */
    return (award>>(bank==FC_AMMO_BOOST ? 4 : 0))&15;
}

static inline enum FcAmmoBank fc_ready_bank(int16_t boost) {
    return boost>0 ? FC_AMMO_BOOST : FC_AMMO_PRIMARY;
}

/* An override changes the HUD contents even at zero. It has no effect
   on which supply the trigger selects. An icon draw can change the mode. */
static inline enum FcAmmoBank fc_counter_bank(unsigned override) {
    return override ? FC_AMMO_BOOST : FC_AMMO_PRIMARY;
}

static inline int fc_boost_icon(unsigned override, int drew_boost_count) {
    return override || drew_boost_count;
}

static inline int fc_trigger_special(uint8_t kind) {
    return (kind>=10 && kind<=12) || kind==14;
}

/* Charge the pre-dispatch count only for committed shots. The per-player
   override alternates adjacent values and can still empty a boost. */
typedef struct {
    uint32_t remaining;
    int restore_primary;
} FcShotCost;

static inline FcShotCost fc_shot_cost(uint32_t count, enum FcAmmoBank bank, int override) {
    uint32_t left=override ? count^1u : count-1;
    return (FcShotCost){left,bank==FC_AMMO_BOOST && (int32_t)left<=0};
}

typedef struct {
    uint8_t countdown;
    int reload;
} FcBurstStep;

static inline FcBurstStep fc_burst_step(uint8_t before) {
    uint8_t next=(uint8_t)(before-1);
    return (FcBurstStep){next,next==0};
}

/* Timer overshoot is observable before the clamp. Inactive timers are
   never written, even when the previous stored value is negative. */
typedef struct {
    uint32_t remainder;
    int advance, clamp;
} FcCooldownStep;

static inline FcCooldownStep fc_cooldown_step(uint32_t before, uint32_t elapsed) {
    if ((int32_t)before<=0) return (FcCooldownStep){before,0,0};
    uint32_t after=before-elapsed;
    return (FcCooldownStep){after,1,(int32_t)after<0};
}
#endif
