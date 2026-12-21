#include "native_actorsvc.h"
#include "native_hinge.h"

static uint32_t square_fixed(uint32_t component) {
    int64_t value=(int32_t)component;
    return (uint32_t)((value*value)>>16);
}

FcShotTerms fc_shot_terms(uint32_t x,uint32_t y,uint32_t z) {
    return (FcShotTerms){square_fixed(x),square_fixed(y),square_fixed(z)};
}

/* Sign-extend both halfwords, wrap the product, then divide unsigned.
   The preview treats a malformed zero range as no loss. */
FcShotFalloff fc_shot_falloff(int16_t strength,uint32_t distance,int16_t range) {
    uint32_t scaled=(distance>>8)*(uint32_t)strength;
    uint32_t divisor=(uint32_t)range;
    if (!divisor) return (FcShotFalloff){0,0};
    return (FcShotFalloff){scaled/divisor,scaled%divisor};
}

uint32_t fc_contact_cost(int16_t health,int16_t strength) {
    int32_t cost=health>strength?health:strength;
    return cost<2?2:(uint32_t)cost;
}

/* The second draw sets a roll rate of one to four. Exactly half a turn
   stays positive. At zero bank, odd rates reverse and even rates
   take a path that writes the same halfword twice. */
FcFallStep fc_fall_step(int16_t bank,uint32_t draw) {
    uint32_t step=(draw&3)+1;
    int reverse=bank>2048 || (!bank && (step&1));
    return (FcFallStep){reverse?0u-step:step,!bank && !reverse};
}

enum FcPartOwnerAction fc_part_owner_action(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return FC_OWNER_SIZE;
    case FC_ACTOR_INIT_METHOD: return FC_OWNER_INIT;
    case FC_ACTOR_DRAW_METHOD: return FC_OWNER_DRAW;
    case FC_ACTOR_RELEASE_METHOD: return FC_OWNER_RELEASE;
    case FC_ACTOR_TICK_METHOD: return FC_OWNER_TICK;
    case FC_HIT_PACKET: case FC_HIT_CONTACT: case FC_HIT_IMPACT: return FC_OWNER_DAMAGE;
    default: return FC_OWNER_COMMON;
    }
}

/* A part without a weapon skips the parent's cadence copy in initsocket.
   The same bit gates squad reconfiguration and the carrier's socket 2. */
int fc_part_uses_cadence(uint8_t flags) {
    return !(flags&FC_HINGE_NO_WEAPON);
}

unsigned fc_carrier_socket(uint8_t flags) {
    return (flags&FC_HINGE_BY_SPEED) && fc_part_uses_cadence(flags)?2:0;
}
