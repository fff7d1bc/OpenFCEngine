/* Effect lifetimes are measured in the original 300 Hz time base. */
#include "native_cloud.h"
#include "math/native_vector.h"

uint32_t fc_effect_duration(uint32_t fixed) {
    return fc_shift_signed(300u*fixed,16);
}

FcCloudAge fc_cloud_age(uint16_t packed,uint32_t elapsed) {
    uint32_t ticks=packed&FC_CLOUD_TIME_MASK;
    if (!ticks) return (FcCloudAge){0,packed,0};
    /* Expiry tests the low halfword. On survival the PC merges the
       whole difference, including any carry into the size bits. */
    uint32_t remaining=ticks-elapsed;
    uint16_t next=(uint16_t)((packed&FC_CLOUD_SIZE_MASK)|remaining);
    return (FcCloudAge){remaining,next,(int16_t)remaining<=0};
}

enum FcCloudTintMode fc_cloud_tint_mode(uint8_t flags) {
    if (flags&1) return FC_CLOUD_BUDGET;
    return (flags&2)?FC_CLOUD_REVERSIBLE:FC_CLOUD_RGB;
}

FcCloudTint fc_cloud_tint(uint8_t flags,uint8_t mask) {
    enum FcCloudTintMode mode=fc_cloud_tint_mode(flags);
    /* Reversing channels use the upper three mask bits. Otherwise
       completed channels stop. A single budget uses only the red rate. */
    if (mode==FC_CLOUD_REVERSIBLE)
        return (FcCloudTint){mode,(mask&8)?-1:1,(mask&16)?-1:1,(mask&32)?-1:1};
    if (mode==FC_CLOUD_BUDGET) return (FcCloudTint){mode,!(mask&1),0,0};
    return (FcCloudTint){mode,!(mask&1),!(mask&2),!(mask&4)};
}

/* Particle coordinates narrow to signed 16-bit cells only after the
 * axis is rounded and scaled. A negative bound requests a random
 * magnitude. Keep the RNG sequence with the parent effect. */
uint32_t fc_cloud_component(uint32_t axis,uint32_t scale) {
    return fc_shift_signed(fc_shift_signed(axis,4)*scale,12);
}

uint32_t fc_cloud_random_magnitude(uint32_t random,uint32_t bound) {
    return ((random&4095u)*(0u-bound))>>12;
}

uint32_t fc_cloud_rate(uint32_t scale,uint32_t reciprocal) {
    return fc_shift_signed(scale*(uint32_t)(int16_t)reciprocal,12);
}

uint32_t fc_cloud_interpolate(uint32_t base,uint32_t delta,uint32_t random) {
    return base+(((random&65535u)*delta)>>16);
}

uint32_t fc_cloud_ticks(uint32_t units) {
    return (uint32_t)((int32_t)units/300);
}

/* Pull velocity toward the emitter's target and then advance the
 * particle. The change of velocity is narrowed before acceleration. */
FcCloudMotion fc_cloud_motion(int16_t velocity,int16_t target,int16_t weight,
                              uint32_t gravity,uint32_t step) {
    uint32_t pull=fc_shift_signed((uint32_t)(target-velocity)*(uint32_t)weight,12);
    uint32_t change=(uint32_t)(int16_t)pull+gravity;
    uint32_t speed=(uint32_t)velocity+fc_shift_signed(change*step,12);
    uint32_t delta=fc_shift_signed((uint32_t)(int16_t)speed*step,12);
    return (FcCloudMotion){speed,delta};
}

uint32_t fc_cloud_gravity(uint32_t speed,int8_t ratio) {
    return (uint32_t)((int32_t)(speed*(uint32_t)ratio)/100);
}

uint32_t fc_cloud_inherit(uint32_t v,uint32_t scale) {
    return fc_shift_signed(fc_shift_signed(v,4)*scale,8);
}

uint32_t fc_cloud_spin(uint32_t v,uint32_t span) {
    return ((v&4095)*span)>>12;
}
