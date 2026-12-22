#ifndef FC_NATIVE_EFFECTSVC_H
#define FC_NATIVE_EFFECTSVC_H
#include <stdint.h>
#include "native_effect_bank.h"

typedef struct {
    uint32_t half_radius;
    uint32_t magnitude;
    uint32_t multiplier;
} FcEffectFalloff;

FcEffectFalloff fc_effect_falloff(uint32_t power,uint32_t radius);
uint32_t fc_effect_projection(uint32_t delta,uint32_t distance,uint32_t coefficient);

typedef struct {
    uint32_t difference;
    int tick,expired;
} FcEffectCountdown;
FcEffectCountdown fc_effect_countdown(uint32_t value,uint32_t elapsed,int include_zero);
uint32_t fc_effect_period(int16_t duration);

enum {
    FC_FX_REMOVE=1, FC_FX_DELAY_DONE=2, FC_FX_RENEW=4, FC_FX_DEFER=8,
    FC_FX_MODE_BANK=2, FC_FX_MODE_STOP=4,
    FC_FX_AT_LAST_REPEAT=8, FC_FX_STOP_WITH_OWNER=16,
    FC_FX_NO_REPEAT=255, FC_FX_NO_DELAY=65535
};
typedef struct { int16_t remaining; int decrement, publish; } FcEffectLimit;
typedef struct { uint8_t remaining; int decrement, last; } FcEffectRepeat;
enum FcEffectStop { FC_FX_KEEP, FC_FX_ASK_STOP, FC_FX_FORCE_STOP };
enum FcEffectCancelScope { FC_FX_CANCEL_BY_ID, FC_FX_CANCEL_BY_ACTOR };
enum FcEffectCancelAction { FC_FX_CANCEL_KEEP, FC_FX_CANCEL_MARK, FC_FX_CANCEL_STOP };

FcEffectLimit fc_effect_limit(int16_t limit);
FcEffectRepeat fc_effect_repeat(int8_t count);
enum FcEffectStop fc_effect_stop_policy(uint8_t policy,uint8_t mode);
enum FcEffectCancelAction fc_effect_cancel_action(enum FcEffectCancelScope scope,uint8_t mode);
int fc_effect_may_defer(int8_t repeats,int16_t delay);
int fc_effect_deferred_done(uint8_t repeats,int16_t delay);

int fc_effect_queues(uint32_t control);
int fc_effect_within_range(uint32_t distance);

int fc_effect_local_cue(uint32_t code);
int fc_effect_first_listener(uint32_t first,uint32_t second);
#endif
