/* Effects are selected by an unsigned byte within a bank. Preserve the
   full 32-bit bank calculation before narrowing to the four-byte table
   offset. Only the two installed banks are initialized at startup. */
#ifndef FC_NATIVE_EFFECT_BANK_H
#define FC_NATIVE_EFFECT_BANK_H
#include <stdint.h>

/* A type byte in the effect definition chooses a constructor, an active
   list and a timing check. There are eight jump slots but only seven
   supported types. The original slot for 0x5b has no constructor. */
enum FcEffectKind {
    FC_EFFECT_RIBBON=0x57, FC_EFFECT_STRAND=0x58, FC_EFFECT_GLOW=0x59,
    FC_EFFECT_PIECES=0x5a, FC_EFFECT_RING=0x5c,
    FC_EFFECT_SPRITE=0x5d, FC_EFFECT_CLOUD=0x5e,
    FC_EFFECT_LAST_SLOT=FC_EFFECT_CLOUD-FC_EFFECT_RIBBON
};
enum FcEffectBucket {
    FC_BUCKET_SPRITE, FC_BUCKET_GLOW, FC_BUCKET_RING, FC_BUCKET_CLOUD,
    FC_BUCKET_PIECES, FC_BUCKET_RIBBON, FC_BUCKET_STRAND, FC_BUCKET_UNKNOWN
};
/* Codes sent to the installed owner callback. The stop request and
   final timer notification have separate return conventions. */
enum FcEffectMethod {
    FC_FX_METHOD_START=0, FC_FX_METHOD_STOP=7,
    FC_FX_METHOD_FINAL=8, FC_FX_METHOD_RELEASE=10
};
enum FcEffectCheck { FC_EFFECT_OTHER, FC_EFFECT_DURATION, FC_EFFECT_INTERVAL };
typedef struct {
    enum FcEffectBucket bucket;
    enum FcEffectCheck timing;
} FcEffectRoute;

static inline FcEffectRoute fc_effect_route(uint32_t kind) {
    switch (kind) {
    case FC_EFFECT_RIBBON:return (FcEffectRoute){FC_BUCKET_RIBBON,FC_EFFECT_DURATION};
    case FC_EFFECT_STRAND:return (FcEffectRoute){FC_BUCKET_STRAND,FC_EFFECT_DURATION};
    case FC_EFFECT_GLOW:  return (FcEffectRoute){FC_BUCKET_GLOW,FC_EFFECT_DURATION};
    case FC_EFFECT_PIECES:return (FcEffectRoute){FC_BUCKET_PIECES,FC_EFFECT_OTHER};
    case FC_EFFECT_RING:  return (FcEffectRoute){FC_BUCKET_RING,FC_EFFECT_INTERVAL};
    case FC_EFFECT_SPRITE:return (FcEffectRoute){FC_BUCKET_SPRITE,FC_EFFECT_OTHER};
    case FC_EFFECT_CLOUD: return (FcEffectRoute){FC_BUCKET_CLOUD,FC_EFFECT_OTHER};
    default:              return (FcEffectRoute){FC_BUCKET_UNKNOWN,FC_EFFECT_OTHER};
    }
}

enum {
    FC_GENERATOR_HEADS=FC_BUCKET_UNKNOWN, FC_GENERATOR_PAGE=256,
    FC_EFFECT_BANKS=2, FC_EFFECT_SLOTS=FC_GENERATOR_PAGE*FC_EFFECT_BANKS
};

static inline uint32_t fc_effect_slot_index(uint32_t bank,uint8_t number) {
    return bank*FC_GENERATOR_PAGE+number;
}
static inline uint32_t fc_effect_bank_offset(uint32_t bank,uint32_t index) {
    return 4*fc_effect_slot_index(bank,(uint8_t)index);
}
#endif
