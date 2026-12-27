#include "weapon_effects.h"
#include "native_projectile.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "platform/records.h"

uint32_t fc_matches_player_impact(uint32_t source) {
    if (!source) return 0;
    FcImpactLookup lookup=fc_impact_lookup(fc_get_u8(source+PC_ACTOR_CLASS));
    /* A split shell stores its source at +192 and a saved center at
       +200. A shot or mine instead uses +200 for its source. */
    switch (lookup.relation) {
    case FC_IMPACT_DIRECT: return 1;
    case FC_IMPACT_NONE: return 0;
    case FC_IMPACT_SPLIT_LINK: source=fc_get_u32(source+PC_IMPACT_OWNER); break;
    case FC_IMPACT_SHOT_OR_MINE_LINK: source=fc_get_u32(source+PC_IMPACT_SOURCE); break;
    }
    return source && fc_impact_link_matches(fc_get_u8(source+PC_ACTOR_CLASS));
}
