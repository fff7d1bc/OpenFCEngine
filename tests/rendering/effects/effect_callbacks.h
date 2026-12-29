#ifndef FC_EFFECT_CALLBACKS_H
#define FC_EFFECT_CALLBACKS_H
#include "rendering/effects/native_effect_bank.h"
#include <stddef.h>

/* A definition chooses a generator type. Each live generator or attachment
   separately stores its handler, which receives the affected effect owner. */
enum FcEffectHandler {
    FC_FX_NONE, FC_FX_RING, FC_FX_CLOUD, FC_FX_SPRITE, FC_FX_FRAGMENT,
    FC_FX_GLOW, FC_FX_STRAND, FC_FX_RIBBON, FC_FX_POINT, FC_FX_CHAIN
};
typedef struct {
    uint32_t method, owner, argument, extra;
    const void *overrides; /* Borrowed by a newly started generator. */
} FcEffectMessage;

_Static_assert(sizeof(FcEffectMessage)==24 && _Alignof(FcEffectMessage)==8 &&
               offsetof(FcEffectMessage,overrides)==16, "effect message ABI");

uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message);
uint32_t fc_ring_effect(FcEffectMessage message);
uint32_t fc_cloud_effect(FcEffectMessage message);
uint32_t fc_sprite_effect(FcEffectMessage message);
uint32_t fc_fragment_effect(FcEffectMessage message);
uint32_t fc_glow_effect(FcEffectMessage message);
uint32_t fc_strand_effect(FcEffectMessage message);
uint32_t fc_ribbon_effect(FcEffectMessage message);
uint32_t fc_point_attachment(FcEffectMessage message);
uint32_t fc_chain_attachment(FcEffectMessage message);
#endif
