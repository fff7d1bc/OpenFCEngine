/* Compare the mission clock to independent binary64 steps using synthetic
   timestamps only. Exercise signed inputs and both sides of a seek. */
#include <assert.h>
#include <fenv.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    double real_origin;
    double play_origin;
    double paused_at;
} FcMissionClock;
typedef struct {
    FcMissionClock clock;
    uint32_t seed;
} FcClockStart;
_Static_assert(sizeof(FcMissionClock)==24 && _Alignof(FcMissionClock)==8 &&
               offsetof(FcMissionClock,play_origin)==8 && offsetof(FcMissionClock,paused_at)==16,
               "binary64 mission clock layout");
_Static_assert(sizeof(FcClockStart)==32 && offsetof(FcClockStart,seed)==24,
               "mission clock and initial seed layout");

FcClockStart fc_clock_start(uint64_t us);
FcMissionClock fc_clock_seek(FcMissionClock clock,uint64_t us,int32_t ticks);
uint32_t fc_play_ticks(FcMissionClock clock,uint64_t us);
uint32_t fc_real_ticks(FcMissionClock clock,uint64_t us);

static int64_t signed64(uint64_t u) {
    if (u<=INT64_MAX) return (int64_t)u;
    return -(int64_t)(UINT64_MAX-u)-1;
}
static uint32_t expected(double elapsed) {
    volatile double first=elapsed*3.;
    volatile double ticks=first*0.0001;
    return (uint32_t)(int64_t)ticks;
}

static void check_raw(uint64_t bits) {
    volatile double now=(double)signed64(bits);
    FcClockStart start=fc_clock_start(bits);
    FcMissionClock clock=start.clock;
    assert(clock.real_origin==now && clock.play_origin==now && !clock.paused_at);
    assert(start.seed==(uint32_t)(now-floor(now*0x1p-31)*0x1p31));
    int32_t seek=(int32_t)(bits>>32);
    volatile double first=(double)seek*10000.;
    volatile double offset=first*(1./3.);
    clock=fc_clock_seek(clock,bits,seek);
    assert(clock.play_origin==now-offset && clock.real_origin==now && !clock.paused_at);
    assert(fc_play_ticks(clock,bits)==expected(now-clock.play_origin));
    assert(fc_real_ticks(clock,0)==expected(-now));
}

int main(void) {
    int mode=fegetround();
    static const uint64_t edges[]={
        0,1,0x7fffffffu,0x80000000u,0xffffffffu,UINT64_C(0x100000000),
        UINT64_C(0x100000001),(UINT64_C(1)<<53)+1,(UINT64_C(1)<<53)+3,
        INT64_MAX,INT64_MAX+UINT64_C(1),INT64_MAX+UINT64_C(2),UINT64_MAX
    };
    for (unsigned i=0;i<sizeof edges/sizeof *edges;i++) check_raw(edges[i]);
    uint64_t bits=0x94a9e3;
    unsigned split=0;
    for (unsigned i=0;i<262144;i++) {
        bits=bits*UINT64_C(6364136223846793005)+UINT64_C(1442695040888963407);
        check_raw(bits);
        /* Load a fractional origin directly to distinguish truncation
           and separate rounding from a precomputed tick rate. */
        int64_t value=signed64(bits)/INT64_C(65536);
        double x=(double)value+0.625;
        FcMissionClock clock={-x,x,0.};
        assert(fc_play_ticks(clock,0)==expected(-x));
        assert(fc_real_ticks(clock,0)==expected(x));
        volatile double first=x*3.;
        volatile double result=first*0.0001;
        if (result!=x*0.0003) ++split;
    }
    assert(split>10000);
    FcMissionClock invalid={NAN,INFINITY,0.};
    assert(!fc_real_ticks(invalid,0) && !fc_play_ticks(invalid,0));
    assert(fegetround()==mode);
    puts("262144 signed raw counters and seeks, 524288 fractional samples");
    return 0;
}
