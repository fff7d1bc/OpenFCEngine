#include "impact.h"
#include "weapon_effects.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"

static void send_impact(uint32_t actor,uint8_t id,const void *overrides) {
    uint32_t bank=fc_matches_player_impact(actor);
    if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_COMPOUND_PART)
        fc_wreckage_impact(actor,id);
    fc_request_effect(actor,id,overrides,bank,0);
}

static uint8_t select_impact(uint32_t slot,unsigned channel,int variant) {
    uint32_t policy=fc_get_u8(fc_get_u32(slot)+PC_IMPACT_POLICY);
    int alternate=fc_impact_alternate(policy,channel,variant) && (fc_random_primary()&1);
    /* Each channel reads the live aggregate, including after a draw. */
    uint32_t position=alternate?PC_IMPACT_ALTERNATE:pc_impact_channel(channel);
    return fc_get_u8(fc_get_u32(slot)+position);
}

void fc_emit_impact(uint8_t selector,uint32_t actor,const void *overrides,uint16_t mask,uint32_t mode) {
    enum FcImpactRoute route=fc_impact_route(fc_get_u32(actor+PC_ACTOR_FLAGS),mode);
    if (route==FC_IMPACT_ACTOR_EFFECT) {
        send_impact(actor,fc_get_u8(actor+PC_IMPACT_SELECTOR),overrides);
        return;
    }
    uint32_t slot=pc_impact_aggregate(selector);
    uint32_t aggregate=fc_get_u32(slot);
    if (!aggregate) return;
    if (route==FC_IMPACT_ALTERNATE_ONLY) {
        uint8_t id=fc_get_u8(aggregate+PC_IMPACT_ALTERNATE);
        if (id) send_impact(actor,id,overrides);
        return;
    }

    /* A nonzero ID counts even if the effect pool is full. When every
       selected ID was zero, channel zero gets a fresh choice. */
    int variant=mode==FC_IMPACT_VARIANT_MODE;
    int found=0;
    for (unsigned i=0;i<FC_IMPACT_CHANNELS;i++) {
        if (!(mask&(1u<<i))) continue;
        uint8_t id=select_impact(slot,i,variant);
        if (!id) continue;
        send_impact(actor,id,overrides);
        found=1;
    }
    if (!found) {
        uint8_t id=select_impact(slot,0,variant);
        if (id) send_impact(actor,id,overrides);
    }
}
