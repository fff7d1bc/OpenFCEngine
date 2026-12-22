#include "native_projectile.h"
#include "math/native_integer.h"

FcImpactLookup fc_impact_lookup(uint32_t actor_class) {
    switch (actor_class) {
    case FC_CLASS_PLAYER:       return (FcImpactLookup){0,FC_IMPACT_DIRECT};
    case FC_CLASS_SHOT:         return (FcImpactLookup){1,FC_IMPACT_SHOT_OR_MINE_LINK};
    case FC_CLASS_SPLIT:        return (FcImpactLookup){2,FC_IMPACT_SPLIT_LINK};
    case FC_CLASS_MINE:         return (FcImpactLookup){3,FC_IMPACT_SHOT_OR_MINE_LINK};
    case FC_CLASS_PLAYER_PROXY: return (FcImpactLookup){4,FC_IMPACT_DIRECT};
    default:                    return (FcImpactLookup){5,FC_IMPACT_NONE};
    }
}

/* Actor flags take priority over the aggregate, even with mode zero. */
enum FcImpactRoute fc_impact_route(uint32_t actor_flags,uint32_t mode) {
    if (actor_flags&FC_IMPACT_EXPLICIT_ID) return FC_IMPACT_ACTOR_EFFECT;
    return mode?FC_IMPACT_MASK:FC_IMPACT_ALTERNATE_ONLY;
}

int fc_impact_alternate(uint32_t flags, uint32_t channel, uint32_t variant) {
    return !(flags&1) && !(channel&255) && (variant&255);
}

/* Both checks use displacement from the quantized spawn point. Test
   range separately since a split callback can change the range. */
int fc_flight_splits(uint8_t kind,uint32_t displacement) {
    return kind==FC_PROJECTILE_SPLIT && (int32_t)displacement>0x3000;
}
int fc_flight_out_of_range(uint32_t displacement,int16_t range) {
    return (int32_t)displacement>(int32_t)range*256;
}

/* Enemy scans exclude the last recipient. On a miss only the middle
   child falls back to that recipient. The other two use the parent. */
FcFlightCompanion fc_flight_companion(unsigned index) {
    return (FcFlightCompanion){index!=0,(index&1)!=0};
}

enum FcFlightStage fc_flight_stage(uint32_t mode) {
    switch (mode) {
    case FC_GUIDANCE_STRAIGHT:return FC_FLIGHT_ADVANCE;
    case FC_GUIDANCE_TRACK:
    case FC_GUIDANCE_BIASED:return FC_FLIGHT_TRACK;
    case FC_GUIDANCE_RISE:return FC_FLIGHT_LIFT;
    default:return FC_FLIGHT_ORIENT;
    }
}

/* The target with a later runtime identity is predicted one step ahead. */
int fc_flight_predict(uint32_t target_id,uint32_t projectile_id) {
    return (int32_t)target_id>(int32_t)projectile_id;
}

/* The biased mode supplies its second normalization distance. Even
   when a tiny distance drops guidance, integrate the capped step. */
FcFlightAim fc_flight_aim(uint32_t step,uint32_t distance) {
    if ((int32_t)step<(int32_t)distance) return (FcFlightAim){FC_FLIGHT_BLEND,step};
    if ((int32_t)distance<FC_FLIGHT_RELEASE_DISTANCE) return (FcFlightAim){FC_FLIGHT_RELEASE,distance};
    return (FcFlightAim){FC_FLIGHT_ALIGN,distance};
}

FcFlightClearance fc_flight_clearance(uint32_t height,uint32_t field) {
    uint32_t gap=height-field;
    return (FcFlightClearance){gap,height+0x200,(int32_t)gap<FC_FLIGHT_MIN_CLEARANCE};
}

/* Publish the candidate first, then the cap on signed overshoot. */
FcFlightRate fc_flight_rate(uint32_t speed,uint32_t elapsed,uint32_t acceleration,uint32_t limit) {
    uint32_t product=elapsed*acceleration;
    uint32_t candidate=speed+(uint32_t)((int32_t)product/16);
    return (FcFlightRate){candidate,limit,(int32_t)product<0?15u:0u,
                          (int32_t)candidate>(int32_t)limit};
}

/* Halving truncates toward zero. Nominal speed then uses an arithmetic
   shift, which rounds a negative remainder down. */
FcFlightDecay fc_flight_decay(uint32_t speed) {
    uint32_t reduced=(uint32_t)((int32_t)speed/2);
    return (FcFlightDecay){reduced,fc_asr32(reduced,4),0u-(speed>>31)};
}

FcFlightLift fc_flight_lift(uint32_t vertical) {
    uint32_t scaled=(vertical+0x8000)*3;
    uint32_t bias=(int32_t)scaled<0?3:0;
    return (FcFlightLift){(uint32_t)((int32_t)scaled/4),bias,scaled+bias};
}

FcFlightSpread fc_flight_spread(unsigned index,uint32_t x,uint32_t y,uint32_t z) {
    uint32_t lateral=index==0?0x2000:index==1?0u-0x2000:0;
    return (FcFlightSpread){x+lateral,y+(index==2?0x2000:0),z+lateral};
}

uint32_t fc_flight_animation(unsigned mode,uint32_t speed,uint32_t elapsed) {
    return mode==1?elapsed:mode==2?elapsed*speed:0;
}

uint32_t fc_flight_spin(uint32_t angle,uint32_t elapsed) {
    return (angle+64*elapsed)&0xfff;
}

uint32_t fc_flight_midpoint(uint32_t previous,uint32_t current) {
    return fc_asr32(previous+current,1);
}

FcAreaLimit fc_area_limit(uint16_t lower) {
    int32_t scaled=(int16_t)lower*8;
    uint32_t value=(uint32_t)(scaled/5);
    /* The deferred flags use the floor of a signed fixed-point
       product plus the sign correction, including exact multiples. */
    unsigned correction=scaled<0;
    return (FcAreaLimit){value,value-correction,correction};
}

int fc_area_available(uint32_t now,uint32_t expires) {
    return (int32_t)now>(int32_t)expires;
}

/* The projectile kind selects a dispatch slot. Keep distinct selectors
   even when they reach the same behavior. The caller observes both.
   The player trigger handles kinds 10, 11, 12 and 14 separately. */
unsigned fc_request_selector(unsigned kind) {
    switch (kind) {
    case 1: case 2: case 3: return 0; /* moving */
    case 4: return 1;                 /* alternate */
    case 5: return 2;                 /* burst */
    case 6: return 3;                 /* timed */
    case 8: return 4;                 /* drop */
    case 9: return 5;                 /* arc */
    case 13: return 6;                /* area */
    case 15: return 7;                /* flash */
    case 17: return 8;                /* queue */
    case 18: case 19: return 9;
    case 20: return 10;               /* alternate */
    case 21: return 11;
    default: return 12;
    }
}

FcRequest fc_request_route(unsigned selector) {
    switch (selector) {
    case 0:case 9:case 11:return FC_REQUEST_MOVING;
    case 1:case 10:return FC_REQUEST_ALTERNATE;
    case 2:return FC_REQUEST_BURST;
    case 3:return FC_REQUEST_TIMED;
    case 4:return FC_REQUEST_DROP;
    case 5:return FC_REQUEST_ARC;
    case 6:return FC_REQUEST_AREA;
    case 7:return FC_REQUEST_FLASH;
    case 8:return FC_REQUEST_QUEUE;
    default:return FC_REQUEST_DEFAULT;
    }
}

int fc_request_uses_target(unsigned type) {
    return type==3 || type==18 || type==19 || type==21;
}
int fc_request_uses_direction(unsigned type) {
    return type==1 || type==9 || fc_request_uses_target(type);
}

uint32_t fc_request_options(uint8_t flags) {
    return ((flags&2)>>1)|((flags&8)>>2);
}
