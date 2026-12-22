#include "native_effectsvc.h"
#include "math/native_integer.h"

FcEffectFalloff fc_effect_falloff(uint32_t power,uint32_t radius) {
    uint32_t fixed=power<<16;
    int positive=(int32_t)fixed>0, outward=(int32_t)radius>0;
    FcEffectFalloff out;
    out.magnitude=positive?fixed:0-fixed;
    out.half_radius=(uint32_t)((int32_t)(outward?radius:0-radius)>>1);
    /* Keep the private player's leave-dividend fallback outside the
       original fixtures, which require a nonzero half radius. */
    uint32_t inverse=out.half_radius?0x80000000u/out.half_radius:0x80000000u;
    uint32_t factor=fc_fixed_product(out.magnitude,inverse);
    out.multiplier=positive==outward?factor:0-factor;
    return out;
}

uint32_t fc_effect_projection(uint32_t delta,uint32_t distance,uint32_t coefficient) {
    int32_t divisor=(int32_t)distance>>8;
    uint32_t value=delta<<4;
    if (divisor) value=(uint32_t)((int64_t)(int32_t)value/divisor);
    return (uint32_t)((int32_t)(value*coefficient)>>12);
}

/* Delays include zero. Repeat and final timers are enabled only by
   strictly positive values. Each expiry is handled once per update. */
FcEffectCountdown fc_effect_countdown(uint32_t value,uint32_t elapsed,int include_zero) {
    if ((int16_t)value<(include_zero?0:1)) return (FcEffectCountdown){value,0,0};
    uint32_t difference=value-elapsed;
    return (FcEffectCountdown){difference,1,(int16_t)difference<=0};
}

uint32_t fc_effect_period(int16_t duration) {
    return ((uint32_t)duration*300u)>>12;
}

/* A zero or negative limit can still publish a delayed successor.
   A positive limit of one is consumed without publishing it. */
FcEffectLimit fc_effect_limit(int16_t limit) {
    return (FcEffectLimit){limit>0?limit-1:limit,limit>0,limit!=1};
}

/* The last repeat publishes zero first. The live policy is sampled
   before replacing that zero with the disabled byte. */
FcEffectRepeat fc_effect_repeat(int8_t count) {
    return (FcEffectRepeat){(uint8_t)(count>0?count-1:count),count>0,count==1};
}

enum FcEffectStop fc_effect_stop_policy(uint8_t policy,uint8_t mode) {
    if (policy&FC_FX_STOP_WITH_OWNER) return FC_FX_FORCE_STOP;
    return mode&FC_FX_MODE_STOP?FC_FX_ASK_STOP:FC_FX_KEEP;
}

/* Both scopes request method 7 when the mode allows it. Otherwise
   only cancellation of a specific ID marks the match for removal. */
enum FcEffectCancelAction fc_effect_cancel_action(enum FcEffectCancelScope scope,uint8_t mode) {
    if (mode&FC_FX_MODE_STOP) return FC_FX_CANCEL_STOP;
    return scope==FC_FX_CANCEL_BY_ID?FC_FX_CANCEL_MARK:FC_FX_CANCEL_KEEP;
}

/* Starting deferral tests the signed count. Ending it recognizes only
   the exact disabled byte or an exhausted delay. */
int fc_effect_may_defer(int8_t repeats,int16_t delay) {
    return repeats>=0 || delay>0;
}
int fc_effect_deferred_done(uint8_t repeats,int16_t delay) {
    return repeats==FC_FX_NO_REPEAT || delay<=0;
}

int fc_effect_queues(uint32_t control) {
    return (control&5)==4;
}
int fc_effect_within_range(uint32_t distance) {
    return (int32_t)distance<0x20000;
}

int fc_effect_local_cue(uint32_t code) {
    code&=255;
    return (code>=0x3d && code<=0x44) || (code>=0x64 && code<=0x76);
}

/* In split-screen these particular cues require player one to be
   strictly closer. The PC falls silent on ties and player-two leads.
   Changing that audible behavior is a separate design decision. */
int fc_effect_first_listener(uint32_t first,uint32_t second) {
    return (int32_t)first<(int32_t)second && fc_effect_within_range(first);
}
