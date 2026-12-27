/* The mission clock counts 300 ticks a second. A normal update takes
   eight ticks. Sample on request so a wait observes both clocks anew. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "mission_clock.h"
#include "native_clocksvc.h"
#include <time.h>
#include <math.h>

FcMissionClock fc_mission_clock;

uint64_t fc_monotonic_us(void) {
    struct timespec stamp;
    clock_gettime(CLOCK_MONOTONIC,&stamp);
    return (uint64_t)stamp.tv_sec*1000000u+(uint64_t)stamp.tv_nsec/1000u;
}

static double timestamp(uint64_t us) {
    return clocksvc_counter((uint32_t)(us>>32),(uint32_t)us,0x1p32);
}

uint32_t fc_clock_start(FcMissionClock *clock,uint64_t us) {
    double now=timestamp(us);
    *clock=(FcMissionClock){now,now,0};
    /* The initial random seed wraps every 2^31 microseconds. */
    return (uint32_t)(now-floor(now*0x1p-31)*0x1p31);
}

void fc_clock_pause(FcMissionClock *clock,uint64_t us) {
    clock->paused_at=timestamp(us);
}

void fc_clock_resume(FcMissionClock *clock,uint64_t us) {
    double paused=clocksvc_binary64(timestamp(us)-clock->paused_at);
    clock->play_origin=clocksvc_binary64(clock->play_origin+paused);
}

/* Both multiplications are rounded separately. Combining the factors
   changes the tick on some boundaries, notably after a seek. */
void fc_clock_seek(FcMissionClock *clock,uint64_t us,int32_t ticks) {
    double elapsed=clocksvc_product(ticks,10000.0,1.0/3.0);
    clock->play_origin=clocksvc_binary64(timestamp(us)-elapsed);
}

static uint32_t ticks(double origin,uint64_t us) {
    double elapsed=clocksvc_binary64(timestamp(us)-origin);
    return (uint32_t)clocksvc_chop(clocksvc_product(elapsed,3.0,1.0/10000.0),0);
}

uint32_t fc_play_ticks(const FcMissionClock *clock,uint64_t us) {
    return ticks(clock->play_origin,us);
}

uint32_t fc_real_ticks(const FcMissionClock *clock,uint64_t us) {
    return ticks(clock->real_origin,us);
}
