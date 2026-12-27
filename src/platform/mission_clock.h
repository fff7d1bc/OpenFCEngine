#ifndef FC_MISSION_CLOCK_H
#define FC_MISSION_CLOCK_H

#include <stdint.h>

/* One timeline per mission, shared by both players. The real clock keeps
   advancing while the play clock is stopped for a map or pause menu. */
typedef struct {
    double real_origin;
    double play_origin;
    double paused_at;
} FcMissionClock;

extern FcMissionClock fc_mission_clock;
uint64_t fc_monotonic_us(void);
uint32_t fc_clock_start(FcMissionClock *clock,uint64_t us);
void fc_clock_pause(FcMissionClock *clock,uint64_t us);
void fc_clock_resume(FcMissionClock *clock,uint64_t us);
void fc_clock_seek(FcMissionClock *clock,uint64_t us,int32_t ticks);
uint32_t fc_play_ticks(const FcMissionClock *clock,uint64_t us);
uint32_t fc_real_ticks(const FcMissionClock *clock,uint64_t us);

#endif
