#include "native_schedsvc.h"
#include "gameplay/weapons/native_projectile.h"
#include "gameplay/missions/native_progression.h"

FcPalettePulse fc_actor_pulse(uint32_t clock) {
    /* Mirror a 64-step counter, add a baseline, saturate at five bits. */
    unsigned phase=(clock>>3)&63;
    unsigned level=8+(phase<32?phase:63-phase);
    if (level>31) level=31;
    unsigned half=level/2;
    return (FcPalettePulse){level,half,level<<11,
        ((level<<16)|(half<<8)|half)<<11,level<<19};
}

uint32_t fc_actor_signal_channel(uint32_t prior,uint8_t damage_kind) {
    /* Only the low word is cleared. The upper half can come from the
       previous actor's callback, including on the very first pass. */
    return (prior&0xffff0000u)|fc_impact_damage_mask(damage_kind);
}

FcActiveUpdate fc_active_update(uint16_t health,uint32_t flags) {
    if (fc_actor_dying(health)) return (FcActiveUpdate){FC_ACTIVE_DEATH,flags};
    if (flags&FC_ACTOR_INJURY_PENDING)
        return (FcActiveUpdate){FC_ACTIVE_SIGNAL,flags&~FC_ACTOR_INJURY_PENDING};
    return (FcActiveUpdate){FC_ACTIVE_NONE,flags};
}

enum FcOrderOwner fc_request_owner(int cpu_matches,int (*player_matches)(unsigned)) {
    if (cpu_matches) return FC_ORDER_CPU;
    if (player_matches(0)) return FC_ORDER_FIRST;
    if (player_matches(1)) return FC_ORDER_SECOND;
    return FC_ORDER_NONE;
}
enum FcOrderOwner fc_release_owner(int cpu_present,int first_match) {
    if (cpu_present) return first_match?FC_ORDER_CPU:FC_ORDER_FIRST;
    return first_match?FC_ORDER_FIRST:FC_ORDER_SECOND;
}

FcOrderCategory fc_order_category(uint8_t kind) {
    uint32_t slot=kind-1u;
    return (FcOrderCategory){slot,slot<FC_ORDER_CATEGORIES};
}

void fc_finish_order(const FcActorOrder *order) {
    order->create(order->context);
    order->action(order->context);
}

void fc_commit_order(const FcActorOrder *order,uint16_t remaining) {
    void *ctx=order->context;
    if (remaining && remaining<=INT16_MAX) order->set_remaining(ctx,remaining-1);
    order->increment_live(ctx);
    if (order->mode(ctx)==FC_SESSION_ASSAULT) order->account(ctx);
    fc_finish_order(order);
}
