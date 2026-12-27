#include "effect_callbacks.h"

uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message) {
    switch (handler) {
    case FC_FX_RING: return fc_ring_effect(message);
    case FC_FX_CLOUD: return fc_cloud_effect(message);
    case FC_FX_SPRITE: return fc_sprite_effect(message);
    case FC_FX_FRAGMENT: return fc_fragment_effect(message);
    case FC_FX_GLOW: return fc_glow_effect(message);
    case FC_FX_STRAND: return fc_strand_effect(message);
    case FC_FX_RIBBON: return fc_ribbon_effect(message);
    case FC_FX_POINT: return fc_point_attachment(message);
    case FC_FX_CHAIN: return fc_chain_attachment(message);
    default: return 0;
    }
}
