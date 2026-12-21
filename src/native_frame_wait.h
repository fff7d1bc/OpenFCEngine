/* A normal simulation step occupies eight ticks at 300 ticks per second.
   Even a sample at the end of tick five has more than six milliseconds
   until the deadline. Keep the final two whole ticks as a safety margin. */
#ifndef FC_NATIVE_FRAME_WAIT_H
#define FC_NATIVE_FRAME_WAIT_H
#include <stdint.h>

enum { FC_FRAME_EARLY_LAST=5, FC_FRAME_SLOW_US=3500, FC_FRAME_WARMUP=32 };

typedef struct {
    unsigned on_time;
    unsigned live_waits;
    unsigned suspensions;
    unsigned short_wake;
} FcWaitSamples;

static inline int fc_frame_early(uint32_t elapsed_ticks) {
    return elapsed_ticks<=FC_FRAME_EARLY_LAST;
}
static inline int fc_frame_can_wait(FcWaitSamples samples,int live,int leaving,int playing) {
    return samples.on_time==FC_FRAME_WARMUP && live && !leaving && playing;
}

/* Learn the actual wake time from waits the front end already needs.
   A slow scheduler or contention on the guest lock disables further
   gameplay waits until a new series of timely front-end samples. */
static inline void fc_frame_wait_observed(FcWaitSamples *samples,uint64_t ticks,uint64_t hz,int gameplay) {
    /* A positive interval can be shorter than a whole microsecond.
       Allow a single such return during calibrated play. Keep requiring
       measurable waits during warmup, and stop on a lost clock, a second
       consecutive short return or a late wake. */
    int valid=ticks && hz && ticks<=UINT64_MAX/1000000;
    uint64_t us=valid ? ticks*1000000/hz : 0;
    if (gameplay) samples->live_waits++;
    if (gameplay && valid && !us && !samples->short_wake && samples->on_time==FC_FRAME_WARMUP) {
        samples->short_wake=1;
        return;
    }
    samples->short_wake=0;
    if (!us || us>FC_FRAME_SLOW_US) {
        samples->on_time=0;
        if (gameplay) samples->suspensions++;
    } else if (!gameplay && samples->on_time<FC_FRAME_WARMUP) {
        samples->on_time++;
    }
}
#endif
