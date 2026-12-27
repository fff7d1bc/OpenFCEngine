/* PC layout for the weapon adapters. Return addresses only. The caller
   owns the width, reads, side effects and any rereads across callbacks. */
#ifndef FC_REWRITE_WEAPON_LAYOUT_H
#define FC_REWRITE_WEAPON_LAYOUT_H
#include "native_weapon.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"

/* The fourth bit of a pickup mask can address the adjoining field.
   In particular, primary[3] aliases boost[0] and boost[3] spans two IDs.
   Keep unsigned address arithmetic even though equipped slots stop at 2. */
enum {
    PC_AMMO_BANK_BYTES=6, PC_WEAPON_PENDING=152, PC_WEAPON_GENERATION=156,
    PC_WEAPON_LATCH=165, PC_WEAPON_HEAVY_TIMER=372, /* two i16, one per socket */
    PC_SHOT_PLAYER_MODEL=376, PC_SHOT_PLAYER_MODEL_BYTES=76,
    /* The gun follows the two independently animated heavy mounts. */
    PC_PLAYER_GUN_MODEL=PC_SHOT_PLAYER_MODEL+2*PC_SHOT_PLAYER_MODEL_BYTES
};
static inline uint32_t pc_weapon_option(uint32_t session, unsigned side) {
    return session+(side ? PC_SESSION_OPTION_TWO : PC_SESSION_OPTION_ONE);
}
static inline uint32_t pc_weapon_cooldown(uint32_t player, uint32_t slot) {
    return player+120+4*slot;
}
static inline uint32_t pc_ammo(uint32_t player, uint32_t slot, enum FcAmmoBank bank) {
    return player+132+(bank==FC_AMMO_BOOST ? PC_AMMO_BANK_BYTES : 0)+2*slot;
}
static inline uint32_t pc_weapon_id(uint32_t player, uint32_t slot) {
    return player+144+slot;
}
static inline uint32_t pc_weapon_burst(uint32_t player, uint32_t slot) {
    return player+147+slot;
}

/* fc_load_player_weapon appends up to six shared definitions. The menu ID
   stored by pc_weapon_id selects a row by its first byte, even when the
   rows are out of order. Each variant has its own projectile kind.
   Activation and depletion swap the first and last descriptor words. */
enum {
    PC_WEAPON_TABLE=0x4c9678, PC_WEAPON_LIMIT=6, PC_WEAPON_BYTES=84,
    PC_WEAPON_COUNT=PC_WEAPON_TABLE+PC_WEAPON_LIMIT*PC_WEAPON_BYTES,
    PC_WEAPON_ID=0, PC_WEAPON_PRIMARY=4, PC_WEAPON_BOOST=36,
    PC_WEAPON_DESCRIPTOR_A=68, PC_WEAPON_DESCRIPTOR_B=80,
    PC_VARIANT_KIND=0, PC_VARIANT_FLAGS=1, PC_VARIANT_START=2,
    PC_VARIANT_CAPACITY=4, PC_VARIANT_BURST=6, PC_VARIANT_RELOAD=8,
    PC_VARIANT_INTERVAL=10, PC_VARIANT_SOUND=28, PC_VARIANT_SPECIAL=31
};
static inline uint32_t pc_weapon_definition(uint32_t row) {
    return PC_WEAPON_TABLE+row*PC_WEAPON_BYTES;
}
static inline uint32_t pc_variant(uint32_t definition, enum FcAmmoBank bank) {
    return definition+(bank==FC_AMMO_BOOST ? PC_WEAPON_BOOST : PC_WEAPON_PRIMARY);
}
static inline uint32_t pc_weapon_delay(uint32_t variant, FcBurstStep burst) {
    return variant+(burst.reload?PC_VARIANT_RELOAD:PC_VARIANT_INTERVAL);
}
#endif
