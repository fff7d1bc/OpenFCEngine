#include "actor_factory.h"
#include "actor_lifecycle.h"
#include "native_compound.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/weapons/impact.h"
#include "platform/records.h"

static void death_effect(uint32_t actor,uint32_t source,uint8_t selector) {
    uint32_t placement[19]={0};
    const void *overrides=NULL;
    if (source && fc_get_u8(source+PC_ACTOR_CLASS)==FC_CLASS_SHOT) {
        /* A shot supplies a direction and contact damage. */
        ((uint8_t *)placement)[73]=2;
        memcpy(placement+1,fc_game_pointer(source+PC_FLIGHT_DIRECTION),12);
        placement[16]=fc_get_u16(source+PC_ACTOR_CONTACT_DAMAGE);
        overrides=placement;
    }
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND);
    fc_emit_impact(selector,actor,overrides,fc_impact_damage_mask(kind),FC_IMPACT_VARIANT_MODE);
}

uint32_t fc_end_actor(uint32_t actor,uint8_t retire,uint8_t emit) {
    FcActorEnd end=fc_actor_end(fc_get_u32(actor+PC_ACTOR_FLAGS));
    if (!end.start) return 0;
    /* Commit the guard before any callback can request another end. */
    uint32_t tagged=fc_get_u32(actor+PC_ACTOR_KILLER);
    fc_set_u32(actor+PC_ACTOR_FLAGS,end.flags);
    FcKillerLookup killer=fc_killer_lookup(tagged);
    uint32_t source=killer.lookup?fc_find_actor_by_id(killer.identity):0;
    uint8_t selector=fc_get_u8(actor+PC_IMPACT_SELECTOR);
    if (selector && emit) death_effect(actor,source,selector);
    if (fc_get_u32(actor+PC_ACTOR_REMAINS)) fc_create_remains(actor);
    if (retire) fc_retire_actor(actor);
    return 1;
}
