/* Class 25 motion. The authored direction byte selects an endpoint.
   The movement sound follows an attempted step, even if a small step
   rounds to zero. A changed pose must reach the endpoint to bounce. */
#ifndef FC_NATIVE_MOVING_PLATFORM_H
#define FC_NATIVE_MOVING_PLATFORM_H
#include <stdint.h>

enum {
    FC_PLATFORM_TURN_FIRST=0,
    FC_PLATFORM_SLIDE_FIRST=1, FC_PLATFORM_SLIDE_THIRD=2,
    FC_PLATFORM_LIFT=3,
    FC_PLATFORM_TURN_SECOND=4, FC_PLATFORM_TURN_THIRD=5,
    FC_PLATFORM_MODES=6,
    FC_PLATFORM_START_FAR=1, FC_PLATFORM_BOUNCE=2,
    FC_PLATFORM_FLOOR=4, FC_PLATFORM_REVERSE_START=8,
    FC_PLATFORM_DIRECTION_COMMAND=80,
    FC_PLATFORM_PLAYING=0x400000,
    FC_PLATFORM_SUPPORTS=24
};

typedef enum { FC_PLATFORM_IDLE, FC_PLATFORM_ROTATE, FC_PLATFORM_SLIDE,
               FC_PLATFORM_RISE } FcPlatformMotion;
static inline FcPlatformMotion fc_platform_motion(uint32_t mode) {
    switch (mode) {
    case FC_PLATFORM_TURN_FIRST:
    case FC_PLATFORM_TURN_SECOND:
    case FC_PLATFORM_TURN_THIRD: return FC_PLATFORM_ROTATE;
    case FC_PLATFORM_SLIDE_FIRST:
    case FC_PLATFORM_SLIDE_THIRD: return FC_PLATFORM_SLIDE;
    case FC_PLATFORM_LIFT: return FC_PLATFORM_RISE;
    default: return FC_PLATFORM_IDLE;
    }
}

/* Angles are in 1/4096 turns. Only the first axis uses a displacement
   relative to the authored heading. The other turns keep that heading. */
static inline uint32_t fc_platform_end_angle(uint32_t mode,uint32_t heading,uint32_t travel) {
    uint32_t start=mode==FC_PLATFORM_TURN_FIRST?heading:0;
    return (start+(travel>>16))&4095;
}
typedef struct { uint32_t first,second,third; } FcPlatformAngles;
static inline FcPlatformAngles fc_platform_angles(uint32_t mode,uint32_t heading,uint32_t angle) {
    if (mode==FC_PLATFORM_TURN_SECOND) return (FcPlatformAngles){heading,angle,0};
    if (mode==FC_PLATFORM_TURN_THIRD) return (FcPlatformAngles){heading,0,angle};
    return (FcPlatformAngles){angle,0,0};
}

/* The authored rate is signed. Only translation drops nonpositive
   rates and then takes its sign from the travel distance. */
static inline uint32_t fc_platform_rate(uint32_t rate) {
    return (uint32_t)((int32_t)rate/300);
}
static inline uint32_t fc_platform_velocity(uint32_t speed,uint8_t direction) {
    return direction?speed:0u-speed;
}

/* Startup inverts the byte after a possible floor registration callback.
   During motion the bounce instead flips only the low bit. Commands
   can supply bytes other than 0 and 1. */
static inline uint8_t fc_platform_reverse_start(uint8_t direction) {
    return (uint8_t)(1-direction);
}
static inline uint8_t fc_platform_bounce(uint8_t direction) {
    return (direction-1u)&1;
}

/* Horizontal movement publishes each proposed coordinate before any
   correction. Zero follows the same strict test as a negative step. */
static inline int fc_platform_passed(uint32_t value,uint32_t target,uint32_t step) {
    return (int32_t)step>0?(int32_t)value>(int32_t)target:(int32_t)value<(int32_t)target;
}

/* Lifts compare the wrapped difference against the signed velocity.
   Keep the unclamped difference for the pending frame. */
typedef struct { uint32_t height,difference; } FcPlatformLift;
static inline FcPlatformLift fc_platform_lift(uint32_t start,uint32_t target,
                                              uint32_t velocity,uint32_t elapsed) {
    uint32_t next=start+velocity*elapsed;
    uint32_t diff=next-target;
    if (((int32_t)diff>0 && (int32_t)velocity>0) ||
        ((int32_t)diff<0 && (int32_t)velocity<0)) next=target;
    return (FcPlatformLift){next,diff};
}
#endif
