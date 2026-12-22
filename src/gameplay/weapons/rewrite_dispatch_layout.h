/* Offsets in an actor fire configuration and a player's weapon variant.
   Their action bytes differ. From the signed impact amount through the
   effect IDs the two records agree. Keep live reads in the adapters. */
#ifndef FC_REWRITE_DISPATCH_LAYOUT_H
#define FC_REWRITE_DISPATCH_LAYOUT_H
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "rewrite_weapon_layout.h"

enum {
    PC_SHOT_AMOUNT=12, PC_SHOT_SPREAD=14, PC_SHOT_MINE_RADIUS=16, /* i16 */
    PC_SHOT_PREDICTION_RATE=18, PC_SHOT_ACCELERATION=20,
    PC_SHOT_REACH=22, PC_SHOT_MINE_LIFETIME=24,             /* i16, base duration */
    PC_SHOT_POINT_EFFECT=26, PC_SHOT_SOURCE_EFFECT=27,      /* u8 */
    PC_SHOT_BANDS=PC_SHOT_POINT_EFFECT, PC_SHOT_CHANNEL=30,/* u8 in projectile requests */
    PC_SHOT_TARGET_RADIUS=PC_ACTOR_MODEL+PC_SHAPE_RADIUS,   /* i16 */
    PC_SHOT_TARGET_VOLUME=PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS, /* i32 */
    PC_SHOT_PLAYER_MODEL=376, PC_SHOT_PLAYER_MODEL_BYTES=76
};

/* Loader and firing code see the whole definition. Construction requests
   start at the common impact amount, including requests built on the stack. */
static inline uint32_t pc_shot_field(uint32_t amount,unsigned offset) {
    return amount+(offset-PC_SHOT_AMOUNT);
}

/* Only the 0x58 definition has the strand parameters below. The source
   effect ID selects bank zero for actors and bank one for players. */
enum {
    PC_STRAND_DEF_SOCKET=30, PC_STRAND_DEF_RADIUS=52,
    PC_STRAND_DEF_WIDTH=72, PC_STRAND_DEF_FLAGS=74
};
static inline uint32_t pc_shot_effect(unsigned bank,uint8_t id) {
    return PC_FX_DEFINITIONS+fc_effect_bank_offset(bank,id);
}
#endif
