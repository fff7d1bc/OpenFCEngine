#include "native_timer.h"

/* Preserve inactive script markers. Subtraction wraps in a 32-bit word
   before the signed cutoff. A live slot gets a store even at zero elapsed. */
FcTimerStep fc_advance_timer(uint32_t value, uint32_t elapsed) {
    if (value == 0 || value > INT32_MAX) return (FcTimerStep){value, false};
    uint32_t left = value - elapsed;
    if (left < FC_MIN_TIMER_REMAINDER || left > INT32_MAX) left = 0;
    return (FcTimerStep){left, true};
}
