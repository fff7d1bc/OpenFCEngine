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

#endif
