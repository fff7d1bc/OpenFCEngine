#ifndef FC_IMPACT_H
#define FC_IMPACT_H

#include <stdint.h>
#include "gameplay/actors/actor_class.h"
#include "gameplay/combat/native_health.h"

enum {
    FC_IMPACT_VARIANT_MODE=2, FC_IMPACT_CHANNELS=5
};
/* The damage packet packs marks into the high nibble of the actor's
   damage-kind byte. Restore channels 1..4. Channel zero is the fallback. */
static inline uint8_t fc_impact_damage_mask(uint8_t damage_kind) {
    return (damage_kind>>3)&0x1e;
}

uint32_t fc_matches_player_impact(uint32_t source);

/* Mode zero selects the alternate effect. Other modes apply the damage
   channels. Variant mode also allows a random choice on channel zero.
   Optional placement overrides are borrowed only during this call. */
void fc_emit_impact(uint8_t selector,uint32_t actor,const void *overrides,uint16_t mask,uint32_t mode);
#endif
