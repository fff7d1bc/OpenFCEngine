/* PC actor update policy. Use unsigned products for guest wraparound. */
#include "native_combat.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/ai/native_flight.h"
#include "math/native_integer.h"

/* Convert authored time to fixed-point update units. Prior to the
   truncation correction the PC quotient is one lower for every negative
   halfword, including exact negative multiples. */
FcCadenceTime fc_cadence_time(int16_t units) {
    int32_t quotient=((int32_t)units*4096)/218;
    return (FcCadenceTime){(uint32_t)quotient,units<0};
}

/* Follow the short arc in a 4096-unit turn. Exact half turns advance in
   the positive direction. Return the unclamped distance and chosen step. */
uint32_t fc_angle_advance(uint32_t current,uint32_t target,uint32_t movement,
                          uint32_t *delta,uint32_t *distance,uint32_t *sign) {
    uint32_t arc=fc_angle_arc(current,target);
    uint32_t step=fc_magnitude32((uint32_t)((int32_t)movement>>16));
    *distance=fc_magnitude32(arc);
    *sign=0u-(arc>>31);
    if (step>*distance) step=*distance;
    *delta=arc>>31?0u-step:step;
    return (current+*delta)&4095;
}

/* Estimate horizontal range for pitch. Near the diagonal the PC uses
   a separate weighted basis before adding a fraction of the other axis. */
FcPoseRange fc_pose_range(uint32_t x,uint32_t z) {
    uint32_t main=fc_magnitude32(x),side=fc_magnitude32(z);
    if ((int32_t)side>(int32_t)main) {
        uint32_t temp=main; main=side; side=temp;
    }
    FcPoseRange range={0};
    if ((int32_t)side>((int32_t)main>>1)) {
        range.rotated=1;
        range.diagonal=side*32;
        range.weighted=main+range.diagonal;
        uint32_t total=range.weighted+74*(main+side);
        side=main-side;
        main=(uint32_t)((int32_t)total>>7);
    }
    range.main=main;
    range.side=(uint32_t)((int32_t)side>>6);
    range.side_term=(uint32_t)((int32_t)side>>2)-range.side;
    return range;
}

enum FcPoseAction fc_pose_action(uint8_t flags) {
    if (flags&FC_POSE_INHIBITED) return FC_POSE_HOLD;
    if (flags&FC_POSE_SPINNING) return FC_POSE_SPIN;
    if (!(flags&FC_POSE_TRACKING)) return FC_POSE_HOLD;
    return flags&FC_POSE_USE_CADENCE?FC_POSE_CADENCE:FC_POSE_SCAN;
}

enum FcPoseCommand fc_pose_command(uint32_t code) {
    if (code<FC_POSE_FIRST_COMMAND || code>FC_POSE_MODEL_COMMAND) return FC_POSE_SKIP;
    if (code==FC_POSE_MODEL_COMMAND) return FC_POSE_MODEL;
    if (code==FC_POSE_ENABLE_COMMAND) return FC_POSE_ENABLE;
    return FC_POSE_AIM;
}

/* The scan compares the signed surface separation after both radii
   have been subtracted, with wraparound. Equality is out of range. */
FcPoseDistance fc_pose_distance(uint32_t length,uint32_t own_radius,uint32_t target_radius,
                               uint32_t limit) {
    uint32_t separation=length-own_radius-target_radius;
    return (FcPoseDistance){separation,(int32_t)separation<(int32_t)limit};
}

/* The PC only masks a clamped heading. Preserve the requested word
   on both boundaries and return the unclipped arc as well. */
FcPoseYaw fc_pose_limit_yaw(uint32_t home,uint32_t wanted) {
    uint32_t arc=fc_angle_arc(home,wanted);
    if ((int32_t)arc<-768) wanted=(home-768)&4095;
    if ((int32_t)arc>768) wanted=(home+768)&4095;
    return (FcPoseYaw){arc,wanted};
}

uint32_t fc_pose_pitch(uint32_t angle) {
    int32_t pitch=(int32_t)fc_asr32(0u-angle,12);
    if (pitch<-512) return 0u-512;
    if (pitch>512) return 512;
    return (uint32_t)pitch;
}

/* Five fixed-point force envelopes, evaluated after the range check. */
uint32_t fc_force_curve(enum FcForceCurve shape,uint32_t scale,uint32_t separation) {
    if (shape==FC_FORCE_FLAT) return 65536;
    uint32_t t=fc_fixed16(scale,separation);
    if (shape==FC_FORCE_FALL || shape==FC_FORCE_FALL_SQUARED) t=65536-t;
    if (shape==FC_FORCE_FALL_SQUARED || shape==FC_FORCE_RISE_SQUARED) t=fc_fixed16(t,t);
    return t;
}

int fc_flight_cycles(uint8_t movement) {
    return movement==FC_FLIGHT_NORMAL || movement==FC_FLIGHT_RETURNING;
}

/* Both kinds can use a supplied movement target. Only ordinary aircraft
   switch to a timed return on a miss. The captain keeps its strategy goal. */
enum FcFlightGoal fc_flight_goal(uint8_t kind,int has_target) {
    if (has_target) return FC_FLIGHT_TARGET;
    return kind==FC_CLASS_CAPTAIN?FC_FLIGHT_STORED_GOAL:FC_FLIGHT_ORPHAN;
}

/* Banking reduces speed. The first division truncates toward zero,
   while the other fixed-point stages round down by arithmetic shifts. */
uint32_t fc_flight_cruise(uint32_t previous_up_y,uint32_t velocity,uint32_t elapsed) {
    uint32_t loss=2*(65536-fc_magnitude32(previous_up_y));
    loss-=(uint32_t)((int32_t)loss/16);
    uint32_t factor=512-(uint32_t)((int32_t)loss>>8);
    uint32_t step=(uint32_t)((int32_t)(velocity*elapsed)>>8);
    return (uint32_t)((int32_t)(factor*step)>>9);
}
