/* Shared timing, attachment references and owner notifications. */
#include "effect_callbacks.h"
#include "rewrite_effect_layout.h"
#include "native_cloud.h"
#include "native_effectsvc.h"
#include "native_generation.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "platform/records.h"

static uint32_t start(uint32_t owner) {
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    uint32_t duration=fc_effect_duration(fc_get_u32(definition+32));
    fc_set_u16(owner+22,duration);
    uint32_t delay=fc_effect_duration(fc_get_u32(definition+PC_FX_DEF_DELAY));
    fc_set_u16(owner+PC_FX_DELAY,delay);
    uint32_t interval=fc_effect_interval((int16_t)fc_get_u16(definition+PC_FX_DEF_PERIOD));
    fc_set_u16(owner+PC_FX_FINAL_TIMER,fc_get_u16(owner+22));
    fc_set_u8(owner+PC_FX_FLAGS,0);
    fc_set_u16(owner+PC_FX_REPEAT_TIMER,interval);
    return delay;
}

/* Mirror the two counts acquired when the effect was bound. The first
   store can change either the mode or the link itself. */
static void release_link(uint32_t owner) {
    uint32_t source=fc_get_u32(owner+PC_FX_ATTACHMENT);
    if (!source) return;
    fc_set_u16(source+PC_FX_LINK_COUNT,fc_get_u16(source+PC_FX_LINK_COUNT)-1);
    if (fc_get_u8(owner+PC_FX_MODE)&FC_FX_MODE_STOP) return;
    source=fc_get_u32(owner+PC_FX_ATTACHMENT);
    fc_set_u16(source+PC_FX_LINK_RETAINED,fc_get_u16(source+PC_FX_LINK_RETAINED)-1);
}

uint32_t fc_prepare_effect(FcEffectMessage message) {
    uint32_t owner=message.owner;
    switch (message.method) {
    case FC_FX_METHOD_START: return start(owner);
    case 1: {
        unsigned keep=FC_FX_REMOVE|FC_FX_DELAY_DONE|FC_FX_DEFER;
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)&keep);
        break;
    }
    case FC_FX_METHOD_RELEASE: release_link(owner); break;
    }
    return 0;
}

static void relay_owner(uint32_t owner) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    if (!link || fc_get_u8(link+PC_FX_LINK_KIND)) return;
    uint32_t actor=fc_get_u32(link+PC_FX_LINK_OWNER);
    if (!actor) return;
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    uint16_t amount=fc_get_u16(definition+PC_FX_DEF_RELAY);
    if (!amount) return;
    FcActorImpact hit={.amount=amount,.kind=1};
    fc_actor_dispatch(fc_get_u32(actor+PC_ACTOR_METHOD),fc_impact_message(actor,&hit,0));
}

uint32_t fc_common_effect_method(FcEffectMessage message) {
    uint32_t owner=message.owner;
    switch (message.method) {
    case FC_FX_METHOD_FINAL:
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
        break;
    case FC_FX_METHOD_STOP:
        if (fc_get_u8(owner+PC_FX_MODE)&FC_FX_MODE_STOP)
            fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
        return 1;
    case 9:
        relay_owner(owner);
        break;
    }
    return 0;
}
