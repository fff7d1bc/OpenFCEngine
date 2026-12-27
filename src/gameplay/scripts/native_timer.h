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

/* The script owns the slots. Keep each write next to its read so a
   shared or observed bank never needs to be copied or written back. */
typedef struct {
    void *context;
    uint32_t (*read)(void *context, unsigned slot);
    void (*write)(void *context, unsigned slot, uint32_t value);
} FcTimerBank;

/* Return the final slot's value without a second read. */
uint32_t fc_advance_mission_timers(const FcTimerBank *bank, uint32_t elapsed);
#endif
