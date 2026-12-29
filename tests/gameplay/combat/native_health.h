/* Health, damage and indicator decisions. All inputs are values. An actor
   can be changed or destroyed by a callback between these decisions. */
#ifndef FC_NATIVE_HEALTH_H
#define FC_NATIVE_HEALTH_H
#include <stdint.h>
#include "math/native_integer.h"

enum FcHealthOption {
    FC_HEALTH_NORMAL, FC_HEALTH_QUARTER_MORE, FC_HEALTH_HALF_MORE, FC_HEALTH_PROTECTED
};

enum FcMeterBand { FC_METER_EMPTY, FC_METER_LOW, FC_METER_HIGH };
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
#endif
