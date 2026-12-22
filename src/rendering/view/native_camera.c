/* Native camera smoothing, in the engine's turn and Q16 units. */
#include "native_camera.h"
#include "math/native_integer.h"
#include "math/native_vector.h"

static int less(uint32_t a,uint32_t b) {
    return (a^0x80000000u)<(b^0x80000000u);
}
static uint32_t truncate_div(uint32_t x,unsigned divisor) {
    uint32_t q=fc_magnitude32(x)/divisor;
    return x>>31 ? 0u-q : q;
}
FcActionSample fc_action_sample(int down,uint32_t previous) {
    if (down) return (FcActionSample){previous==2?0u:3u,1};
    return (FcActionSample){previous==3?1u:2u,previous!=2};
}

static uint32_t signed_angle(uint32_t x) {
    return ((x+2048u)&4095u)-2048u;
}
FcAngle fc_camera_angle(uint32_t from,uint32_t to,uint32_t steps) {
    FcAngle result={0};
    uint32_t start=signed_angle(from),target=signed_angle(to);
    uint32_t distance=target-start;
    result.remainder=fc_magnitude32(distance);
    if (result.remainder>=2048) start+=distance>>31 ? -4096u:4096u;
    result.start=start;
    result.target=target;
    uint32_t value=start;
    for (uint32_t t=0;less(t,steps);t++) {
        uint32_t sum=value*31u+target;
        result.remainder=sum>>31 ? 31u:0;
        value=truncate_div(sum,32);
    }
    if (value==start) {
        if (value==target) result.end=FC_ANGLE_EQUAL;
        else {
            /* The minimum step follows the original difference, even
               across a turn boundary. Negative time skips the blend. */
            uint32_t extent=fc_magnitude32(distance);
            uint32_t n=less(extent,steps)?extent:steps;
            result.correction=n;
            result.end=distance>>31?FC_ANGLE_STEP_DOWN:FC_ANGLE_STEP_UP;
            value+=distance>>31 ? 0u-n:n;
        }
    }
    result.value=value;
    return result;
}

FcPitch fc_camera_pitch(uint32_t pitch) {
    /* The shift truncates the signed pitch difference to 16 bits. */
    uint32_t curve=0x10000u+truncate_div((330u-pitch)<<16,600);
    uint32_t complement=0x10000u-fc_fixed_product(curve,curve);
    uint32_t offset=2u*complement;
    uint32_t height=offset+0xd800u;
    return (FcPitch){curve,complement,offset,less(height,0x9000u)?0x9000u:height};
}

FcHeightDrive fc_height_drive(uint32_t error) {
    uint32_t scale=error*8;
    uint32_t square=fc_fixed_product(scale,scale);
    return (FcHeightDrive){scale,square,truncate_div(fc_fixed_product(scale,square),8)};
}
uint32_t fc_height_offset(uint32_t error,uint32_t accumulated,uint32_t delta) {
    uint32_t motion=fc_shift_signed(accumulated,14)*delta;
    if (less(fc_magnitude32(motion),256)) motion=0;
    return less(fc_magnitude32(error),fc_magnitude32(motion))?error:motion;
}
