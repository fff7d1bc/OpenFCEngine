/* Sample the host clock on request. The mission update owns the time conversion. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "mission_clock.h"
#include <errno.h>
#include <time.h>

_Noreturn void fc_player_fatal(const char *format,...);

uint64_t fc_monotonic_us(void) {
    struct timespec stamp;
    if(clock_gettime(CLOCK_MONOTONIC,&stamp))
        fc_player_fatal("clock_gettime(CLOCK_MONOTONIC) failed (errno %d)",errno);
    return (uint64_t)stamp.tv_sec*1000000u+(uint64_t)stamp.tv_nsec/1000u;
}
