#ifndef FC_NATIVE_COMBAT_H
#define FC_NATIVE_COMBAT_H
#include <stdbool.h>
#include <stdint.h>
#include "math/native_integer.h"

typedef struct { uint32_t whole,negative; } FcCadenceTime;
FcCadenceTime fc_cadence_time(int16_t units);

uint32_t fc_angle_advance(uint32_t current,uint32_t target,uint32_t movement,
                          uint32_t *delta,uint32_t *distance,uint32_t *sign);
static inline uint32_t fc_fixed16(uint32_t a,uint32_t b) {
    return (uint32_t)(((int64_t)(int32_t)a*(int32_t)b)>>16);
}

typedef struct {
    uint32_t main,side,side_term,diagonal,weighted;
    int rotated;
} FcPoseRange;
FcPoseRange fc_pose_range(uint32_t x,uint32_t z);
static inline uint32_t fc_angle_arc(uint32_t from,uint32_t to) {
    uint32_t arc=(to-from)&4095;
    return arc>2048?arc-4096:arc;
}
static inline uint32_t fc_pose_advance(uint32_t from,uint32_t arc,uint32_t step) {
    uint32_t span=fc_magnitude32(arc);
    if ((int32_t)step>(int32_t)span) step=span;
    return from+(arc>>31?0u-step:step);
}

/* The definition and the live actor use different flag assignments.
   Construction clears spin on the descriptor when either tracking mode
   is selected. If both bits are live at update time, spin wins. */
enum {
    FC_COMPONENT_AIM_CADENCE=1, FC_COMPONENT_AIM_PITCH=2,
    FC_COMPONENT_AIM_SCAN=4, FC_COMPONENT_SPIN=8,
    FC_COMPONENT_SUPPORT=16, FC_COMPONENT_LIMIT_YAW=32,
    FC_COMPONENT_TRACK_DIVISOR=218, FC_COMPONENT_SPIN_DIVISOR=300,
    FC_COMPONENT_MODEL_CLASS=30, FC_COMPONENT_MODEL_COUNT=4
};
enum {
    FC_POSE_TRACKING=1, FC_POSE_SPINNING=2, FC_POSE_INHIBITED=4,
    FC_POSE_AIM_PITCH=8, FC_POSE_USE_CADENCE=16, FC_POSE_SUPPORT=32,
    FC_POSE_LIMIT_YAW=64, FC_POSE_SCAN_PERIOD=1500
};
static inline int fc_component_tracks(uint8_t options) {
    return (options&(FC_COMPONENT_AIM_CADENCE|FC_COMPONENT_AIM_SCAN))!=0;
}
enum FcPoseAction { FC_POSE_HOLD, FC_POSE_SPIN, FC_POSE_CADENCE, FC_POSE_SCAN };
enum FcPoseAction fc_pose_action(uint8_t flags);

/* Unknown messages advance past the slot. Every recognized command
   consumes it, even a model selection that cannot be applied. */
enum {
    FC_POSE_FIELD_BASE=40, FC_POSE_FIRST_COMMAND=41,
    FC_POSE_ENABLE_COMMAND=45, FC_POSE_MODEL_COMMAND=46
};
enum FcPoseCommand { FC_POSE_AIM, FC_POSE_ENABLE, FC_POSE_MODEL, FC_POSE_SKIP };
enum FcPoseCommand fc_pose_command(uint32_t code);
static inline uint8_t fc_pose_field(uint32_t code) {
    return (uint8_t)(code-FC_POSE_FIELD_BASE);
}
static inline uint8_t fc_pose_enable(uint8_t flags,uint32_t enabled,uint8_t inhibit) {
    return enabled?flags&~FC_POSE_INHIBITED:flags|inhibit;
}
static inline int fc_pose_model_slot(uint8_t type,int32_t slot,int32_t count) {
    return type==FC_COMPONENT_MODEL_CLASS && slot>=0 && slot<count;
}

/* A missing scan field turns the component around. A missing, stale
   or out-of-range target returns it to its authored home yaw instead. */
static inline uint32_t fc_pose_reverse(uint16_t yaw) {
    return (yaw-2048u)&4095;
}
static inline uint16_t fc_pose_countdown(uint16_t ticks,uint16_t elapsed) {
    return (uint16_t)(ticks-elapsed);
}
static inline int fc_pose_scan_due(int16_t remaining) {
    return remaining<=0;
}
static inline uint32_t fc_pose_scan_range(int16_t value) {
    return (uint32_t)value<<4;
}
typedef struct { uint32_t separation; int in_range; } FcPoseDistance;
FcPoseDistance fc_pose_distance(uint32_t length,uint32_t own_radius,uint32_t target_radius,
                               uint32_t limit);

typedef struct { uint32_t arc,yaw; } FcPoseYaw;
FcPoseYaw fc_pose_limit_yaw(uint32_t home,uint32_t wanted);
uint32_t fc_pose_pitch(uint32_t angle);
static inline uint32_t fc_pose_movement(int16_t rate,uint32_t elapsed) {
    return (uint32_t)rate*elapsed;
}

enum FcForceCurve {
    FC_FORCE_FLAT, FC_FORCE_FALL, FC_FORCE_FALL_SQUARED,
    FC_FORCE_RISE, FC_FORCE_RISE_SQUARED
};
uint32_t fc_force_curve(enum FcForceCurve shape,uint32_t scale,uint32_t separation);
static inline int fc_force_overshoot(uint32_t velocity,uint32_t separation) {
    return (int32_t)fc_magnitude32(velocity)>(int32_t)fc_magnitude32(separation);
}

/* Ordinary aircraft search in every movement state. Only pursuit and
   return alternate on a second clock. Neither reload carries overrun. */
int fc_flight_cycles(uint8_t movement);
static inline uint16_t fc_flight_search_delay(uint32_t draw) {
    return 900+(draw&511);
}
/* The bonus uses the signed low half of the interval. Keep the whole
   base for the final addition until the caller stores the halfword. */
static inline uint32_t fc_flight_delay(uint32_t base,uint32_t random) {
    return base+(((random&255)*(uint32_t)(int16_t)base)>>10);
}

/* Quantize each displacement before taking its magnitude. Keep the
   signed Z component until the X limit admits a second comparison. */
typedef struct { uint32_t delta,distance; } FcFlightAxis;
static inline FcFlightAxis fc_flight_axis(uint32_t position,uint32_t origin) {
    uint32_t delta=fc_asr32(position-origin,8);
    return (FcFlightAxis){delta,fc_magnitude32(delta)};
}
static inline int fc_flight_within(FcFlightAxis axis,int16_t limit) {
    return (int32_t)axis.distance<=limit;
}

enum FcFlightGoal { FC_FLIGHT_TARGET, FC_FLIGHT_STORED_GOAL, FC_FLIGHT_ORPHAN };
enum FcFlightGoal fc_flight_goal(uint8_t kind,int has_target);
enum { FC_FLIGHT_MIN_HOME_TICKS=1200 };
static inline uint16_t fc_flight_outside_delay(uint32_t draw) {
    return FC_FLIGHT_MIN_HOME_TICKS+(draw&2047);
}
static inline uint16_t fc_flight_orphan_delay(int16_t interval) {
    return interval>FC_FLIGHT_MIN_HOME_TICKS?interval:FC_FLIGHT_MIN_HOME_TICKS;
}

/* On landing the captain reuses the movement timer for the reset.
   The command handler expires this one at zero. */
static inline uint16_t fc_flight_landing_periods(uint16_t level) {
    return (uint16_t)(14-level);
}
static inline uint16_t fc_flight_landing_delay(uint16_t level) {
    return (uint16_t)(150*fc_flight_landing_periods(level));
}

/* Y coordinates are signed 16.16 words. Add each signed height offset
   to the terrain plus model clearance before choosing a side. Only that
   side's limit is read, and only the sloping interval needs a scale. */
typedef struct {
    uint32_t floor,actual,preferred;
    bool lower;
} FcFlightBand;
typedef struct {
    uint32_t edge,error;
    int32_t fixed_lift; /* zero selects the slope */
} FcFlightCorrection;
FcFlightBand fc_flight_band(uint32_t floor,int16_t height,uint32_t actual);
FcFlightCorrection fc_flight_correction(FcFlightBand band,int16_t limit);
uint32_t fc_flight_slope(uint32_t fraction);
uint32_t fc_flight_vertical(uint32_t lift);

/* History and direction decay separately. The direction cap applies
   before the final normalization, so the resulting Y can exceed it. */
typedef struct { uint32_t combined,loss,damped; } FcFlightTilt;
typedef struct { int32_t value,compared; } FcFlightPitch;
uint32_t fc_flight_bank_y(uint32_t history);
FcFlightTilt fc_flight_tilt(uint32_t direction_y,uint32_t request_y);
FcFlightPitch fc_flight_pitch(int32_t scaled_y);
uint32_t fc_flight_cruise(uint32_t previous_up_y,uint32_t velocity,uint32_t elapsed);
#endif
