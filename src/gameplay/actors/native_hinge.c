#include "native_hinge.h"
#include "math/native_integer.h"

/* Two root calls consume these terms. Shift the horizontal sum as a
   unit and the vertical square separately before combining them. */
FcTriggerBounds fc_trigger_bounds(uint32_t x,uint32_t y,uint32_t z) {
    uint32_t zz=z*z;
    uint32_t planar=fc_asr32(x*x+zz,8);
    uint32_t vertical=fc_asr32(y*y,8);
    return (FcTriggerBounds){zz,planar,vertical,planar+vertical};
}

/* Unit angles turn in a 4096-step circle. An exact half turn goes
   in the positive direction. The rate product wraps before comparison. */
uint32_t fc_hinge_distance(uint32_t target,uint32_t current) {
    uint32_t difference=(target-current)&FC_HINGE_TURN_MASK;
    return difference>FC_HINGE_HALF_TURN?difference-4096:difference;
}

uint32_t fc_hinge_motion(uint32_t distance,uint32_t rate,uint32_t ticks) {
    uint32_t bound=fc_magnitude32(distance);
    uint32_t step=rate*ticks;
    if ((int32_t)step>(int32_t)bound) step=bound;
    return distance>>31?0u-step:step;
}

/* Apply only to a changed request. Keep the original value inside the
   arc, even when it is a sign-extended, unnormalized home heading. */
uint32_t fc_hinge_limit_yaw(uint32_t target,uint32_t home) {
    int32_t angle=(int32_t)fc_hinge_distance(target,home);
    if (angle>FC_HINGE_YAW_LIMIT) return fc_hinge_angle(home,FC_HINGE_YAW_LIMIT);
    if (angle<-FC_HINGE_YAW_LIMIT) return fc_hinge_angle(home,-FC_HINGE_YAW_LIMIT);
    return target;
}

/* Both cutoffs are strict. For odd limits, the span used in the
   division can differ from the distance between cutoffs. Keep the
   preview's 1024 fallback for a malformed zero divisor. */
FcHingeSpeed fc_hinge_speed(uint32_t limit,uint32_t speed) {
    uint32_t quarter=fc_asr32(limit,2),upper=limit-quarter;
    if ((int32_t)speed>(int32_t)upper) return (FcHingeSpeed){upper,0};
    if ((int32_t)speed<(int32_t)quarter) return (FcHingeSpeed){upper,1024};
    int32_t span=(int32_t)fc_asr32(limit,1);
    int32_t position=(int32_t)((quarter-speed)<<10);
    return (FcHingeSpeed){upper,span?1024u+(uint32_t)(position/span):1024u};
}

/* Rotate one pair at a time. Each product loses its own low 16 bits. */
FcHingeAxes fc_hinge_rotate(uint32_t up,uint32_t forward,uint32_t sine,uint32_t cosine) {
    return (FcHingeAxes){
        fc_fixed_product(up,cosine)-fc_fixed_product(forward,sine),
        fc_fixed_product(forward,cosine)+fc_fixed_product(up,sine)
    };
}

/* The elevation lookup also observes the first weighted term, but only
   on the diagonal branch of the horizontal distance approximation. */
FcHingeRange fc_hinge_range(uint32_t dx,uint32_t dz) {
    uint32_t x=fc_magnitude32(dx),z=fc_magnitude32(dz);
    bool x_major=(int32_t)x>(int32_t)z;
    uint32_t large=x_major?x:z,small=x_major?z:x;
    bool diagonal=(int32_t)small>(int32_t)fc_asr32(large,1);
    return (FcHingeRange){fc_distance2(dx,dz),diagonal,75*large};
}

uint32_t fc_hinge_elevation(uint32_t heading) {
    int32_t pitch=(int32_t)fc_asr32(0u-heading,12);
    if (pitch<-FC_HINGE_PITCH_LIMIT) return (uint32_t)-FC_HINGE_PITCH_LIMIT;
    if (pitch>FC_HINGE_PITCH_LIMIT) return FC_HINGE_PITCH_LIMIT;
    return (uint32_t)pitch;
}
