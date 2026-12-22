/* Health, damage and indicator decisions. All inputs are values. An actor
   can be changed or destroyed by a callback between these decisions. */
#ifndef FC_NATIVE_HEALTH_H
#define FC_NATIVE_HEALTH_H
#include <stdint.h>
#include "math/native_integer.h"

enum FcHealthOption {
    FC_HEALTH_NORMAL, FC_HEALTH_QUARTER_MORE, FC_HEALTH_HALF_MORE, FC_HEALTH_PROTECTED
};

typedef struct {
    uint32_t hundredths;  /* pre-division value retained by the caller */
    int32_t limit;        /* before narrowing the actor and meter stores */
    int protect;
} FcInitialHealth;

/* Cooperative missions add half first, with truncation toward zero.
   Other options scale the already rounded result. An unknown option
   reaches division without scaling. */
static inline int32_t fc_coop_health_bonus(int32_t health) {
    return health/2;
}
static inline FcInitialHealth fc_initial_health(uint32_t base,unsigned option) {
    uint32_t amount=base;
    switch (option) {
    case FC_HEALTH_NORMAL: amount*=100; break;
    case FC_HEALTH_QUARTER_MORE: amount*=125; break;
    case FC_HEALTH_HALF_MORE: amount*=150; break;
    case FC_HEALTH_PROTECTED: amount=3276700; break;
    }
    int32_t limit=(int32_t)amount/100;
    return (FcInitialHealth){amount,limit>INT16_MAX?INT16_MAX:limit,option==FC_HEALTH_PROTECTED};
}

enum FcMeterBand { FC_METER_EMPTY, FC_METER_LOW, FC_METER_HIGH };
static inline enum FcMeterBand fc_initial_band(int32_t amount,int32_t threshold) {
    return amount>threshold ? FC_METER_HIGH : amount>0 ? FC_METER_LOW : FC_METER_EMPTY;
}
/* Unlike initialization, refresh promotes equality and needs no prior
   state in this case. A drop can issue at most one notification per call. */
static inline int fc_meter_promotes(int32_t amount,int32_t threshold) {
    return amount>=threshold;
}
enum FcMeterDrop { FC_METER_UNCHANGED, FC_METER_WARN, FC_METER_DRAINED };
static inline enum FcMeterDrop fc_meter_drop(uint8_t previous,uint32_t amount) {
    if (previous==FC_METER_HIGH) return FC_METER_WARN;
    if (previous==FC_METER_LOW && !amount) return FC_METER_DRAINED;
    return FC_METER_UNCHANGED;
}

typedef struct {
    int32_t proposed; /* comparison before clamping */
    int32_t applied;  /* full amount passed to the meter */
} FcHealthAward;
static inline FcHealthAward fc_health_award(int32_t current,int32_t maximum,uint32_t amount) {
    int32_t proposed=(int32_t)((uint32_t)current+amount);
    return (FcHealthAward){proposed,proposed>maximum?maximum:proposed};
}

enum {
    FC_ACTOR_REJECT_HITS=0x80, FC_ACTOR_INJURY_PENDING=0x4000, FC_ACTOR_SKIP_BANDS=0x40000,
    FC_ACTOR_END_GUARD=0x01000000, FC_ACTOR_HIT=0x2000000,
    FC_IMPACT_ID_TAG=0x40000000, FC_SOURCE_MASK=0x3fffffff,
    FC_IMPACT_EFFECT_TIME=600
};

/* Zero health can still change bands. A negative signed halfword
   suppresses refresh and takes priority over an outstanding notice. */
static inline int fc_actor_dying(uint16_t health) { return health>INT16_MAX; }

/* Actor injury effects use four bands, separate from the player's meter.
   The quarter belongs to the lower band, half and three quarters to the
   higher band. Test in this order even when the thresholds coincide. */
enum FcHealthBand {
    FC_HEALTH_BAND_CRITICAL, FC_HEALTH_BAND_LOW, FC_HEALTH_BAND_HIGH, FC_HEALTH_BAND_CLEAR
};
typedef struct {
    enum FcHealthBand band;
    int32_t threshold;  /* final comparison for this band */
} FcHealthReading;
static inline FcHealthReading fc_health_band(int32_t health,int32_t maximum) {
    int32_t quarter=(int32_t)fc_asr32((uint32_t)maximum,2);
    if (health<=quarter) return (FcHealthReading){FC_HEALTH_BAND_CRITICAL,quarter};
    int32_t half=(int32_t)fc_asr32((uint32_t)maximum,1);
    if (health<half) return (FcHealthReading){FC_HEALTH_BAND_LOW,half};
    /* The PC wraps the product before the signed shift. */
    int32_t upper=(int32_t)fc_asr32(3u*(uint32_t)maximum,2);
    return (FcHealthReading){health<upper?FC_HEALTH_BAND_HIGH:FC_HEALTH_BAND_CLEAR,upper};
}

/* Both recovery and damage can request effects. A repeated request
   still writes the pending bit, even if the active pass has yet to run. */
static inline int fc_injury_requested(uint32_t aggregate,uint32_t previous,uint32_t current) {
    return aggregate && current!=previous;
}

enum FcHitMethod { FC_HIT_PACKET=9, FC_HIT_CONTACT=11, FC_HIT_IMPACT=14 };
typedef struct {
    unsigned mark;     /* additional damage-kind bits */
    int update_kind;   /* even a zero mark can require the write */
    int start_effect;
} FcHitEffect;
static inline FcHitEffect fc_hit_effect(uint8_t kind) {
    return (FcHitEffect){(uint8_t)((kind&0xfeu)<<3),kind>1,kind==16};
}

/* The packet path accepts the full unsigned amount. Contact amounts
   are signed halfwords, and a negative one never heals a target. */
static inline int fc_hit_positive(enum FcHitMethod method,uint16_t raw) {
    return method==FC_HIT_PACKET ? raw!=0 : (int16_t)raw>0;
}

/* The player path has already rejected nonpositive amounts and checked
   the overrides. Protection is a signed timer. Keep the whole subtraction
   until the player and proxy each receive its low halfword. */
typedef struct { uint32_t remaining; int apply; } FcPlayerDeduction;
static inline FcPlayerDeduction fc_player_deduction(uint32_t health,uint32_t amount,
                                                    int16_t protection) {
    if (protection>0) return (FcPlayerDeduction){health,0};
    return (FcPlayerDeduction){health-amount,1};
}

typedef struct { unsigned stored, shake; } FcDamageFeedback;
/* Requires a nonzero maximum, as in the original positive-health path.
   Preserve the 32-bit product before division and the wrapped addition.
   Strength for the camera is clamped independently of stored feedback. */
static inline FcDamageFeedback fc_damage_feedback(uint32_t amount,int16_t maximum,int16_t previous) {
    int32_t product=(int32_t)(amount*5120u);
    uint32_t increment=(uint32_t)((int64_t)product/maximum);
    int32_t sum=(int32_t)(increment+(uint32_t)previous);
    unsigned strength=sum<0?0:(unsigned)sum;
    return (FcDamageFeedback){strength>450?450:strength,strength>512?512:strength};
}
static inline unsigned fc_damage_shake(FcDamageFeedback feedback,int alternate) {
    return alternate?feedback.shake/2:feedback.shake;
}
#endif
