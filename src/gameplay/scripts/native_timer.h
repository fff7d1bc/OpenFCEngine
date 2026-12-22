#ifndef FC_NATIVE_TIMER_H
#define FC_NATIVE_TIMER_H
#include <stdbool.h>
#include <stdint.h>

enum { FC_MISSION_TIMERS = 32, FC_MIN_TIMER_REMAINDER = 5 };
typedef struct {
    uint32_t value;
    bool store;
} FcTimerStep;

FcTimerStep fc_advance_timer(uint32_t value, uint32_t elapsed);
#endif
