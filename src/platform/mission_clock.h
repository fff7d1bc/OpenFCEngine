#ifndef FC_MISSION_CLOCK_H
#define FC_MISSION_CLOCK_H

#include <stdint.h>
uint64_t fc_monotonic_us(void);

#ifndef FC_DESKTOP_PLAYER
/* Only standalone tests call the Rust timeline through C. */
#include <stddef.h>

/* One timeline per mission, shared by both players. The real clock keeps
   advancing while the play clock is stopped for a map or pause menu. */
typedef struct {
    double real_origin;
    double play_origin;
    double paused_at;
} FcMissionClock;
_Static_assert(sizeof(FcMissionClock)==24 && _Alignof(FcMissionClock)==8 &&
               offsetof(FcMissionClock,play_origin)==8 && offsetof(FcMissionClock,paused_at)==16,
               "binary64 mission clock layout");

uint32_t fc_clock_start(FcMissionClock *clock,uint64_t us);
void fc_clock_pause(FcMissionClock *clock,uint64_t us);
void fc_clock_resume(FcMissionClock *clock,uint64_t us);
void fc_clock_seek(FcMissionClock *clock,uint64_t us,int32_t ticks);
uint32_t fc_play_ticks(const FcMissionClock *clock,uint64_t us);
uint32_t fc_real_ticks(const FcMissionClock *clock,uint64_t us);

#endif

#endif
