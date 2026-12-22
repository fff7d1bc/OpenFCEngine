#include <assert.h>
#include "gameplay/missions/native_frame_wait.h"
#include "ui/native_menu_clock.h"

static void preflight(FcWaitSamples *samples,uint64_t us) {
    for (unsigned i=0;i<31;i++) {
        fc_frame_wait_observed(samples,us,1000000,0);
        assert(!fc_frame_can_wait(*samples,1,0,1));
    }
    fc_frame_wait_observed(samples,us,1000000,0);
}

static void check_raw_clock(void) {
    FcWaitSamples s={0};
    /* A warmup sample under a microsecond still restarts calibration. */
    for (unsigned i=0;i<31;i++) fc_frame_wait_observed(&s,10000,10000000,0);
    FcWaitSamples unready=s;
    fc_frame_wait_observed(&unready,8,10000000,1);
    assert(!unready.on_time && !unready.short_wake && unready.suspensions==1 && unready.live_waits==1);
    fc_frame_wait_observed(&s,8,10000000,0);
    assert(!s.on_time && !s.short_wake && !s.live_waits);
    preflight(&s,1000);
    FcWaitSamples menu=s;
    fc_frame_wait_observed(&menu,8,10000000,0);
    assert(!menu.on_time && !menu.short_wake);
    FcWaitSamples whole=s;
    fc_frame_wait_observed(&whole,10,10000000,1);
    assert(!whole.short_wake && fc_frame_can_wait(whole,1,0,1));
    /* A real 800 ns wake at a 10 MHz clock followed by a normal wait. */
    fc_frame_wait_observed(&s,8,10000000,1);
    assert(fc_frame_can_wait(s,1,0,1) && s.short_wake && s.live_waits==1 && !s.suspensions);
    fc_frame_wait_observed(&s,10120,10000000,1);
    assert(fc_frame_can_wait(s,1,0,1) && !s.short_wake);

    /* Leave the whole-microsecond threshold and both boundaries intact. */
    for (unsigned i=1;i<=9;i++) {
        fc_frame_wait_observed(&s,i,10000000,1);
        assert(s.short_wake && fc_frame_can_wait(s,1,0,1));
        fc_frame_wait_observed(&s,10,10000000,1);
        assert(!s.short_wake && fc_frame_can_wait(s,1,0,1));
    }
    fc_frame_wait_observed(&s,35009,10000000,1);
    assert(!s.short_wake && fc_frame_can_wait(s,1,0,1));
    fc_frame_wait_observed(&s,35010,10000000,1);
    assert(!fc_frame_can_wait(s,1,0,1) && s.suspensions==1 && s.live_waits==22);

    /* No exception for a stopped clock, invalid frequency, overflow, a
       second short wake or an overrun. Require fresh menu samples. */
    const struct { uint64_t ticks, hz; int allowed_once; } bad[]={
        {0,10000000,0}, {8,0,0}, {UINT64_MAX,10000000,0},
        {UINT64_MAX/1000000+1,10000000,0}, {9,10000000,1}, {35010,10000000,0}
    };
    for (unsigned i=0;i<sizeof bad/sizeof bad[0];i++) {
        preflight(&s,1000);
        FcWaitSamples first=s;
        fc_frame_wait_observed(&first,bad[i].ticks,bad[i].hz,1);
        assert(fc_frame_can_wait(first,1,0,1)==bad[i].allowed_once);
        fc_frame_wait_observed(&s,8,10000000,1);
        assert(s.short_wake && fc_frame_can_wait(s,1,0,1));
        fc_frame_wait_observed(&s,bad[i].ticks,bad[i].hz,1);
        assert(!s.short_wake && !s.on_time && s.suspensions==i+2);
        assert(!fc_frame_can_wait(s,1,0,1));
    }
    preflight(&s,1000);
    fc_frame_wait_observed(&s,1,10000000,1);
    fc_frame_wait_observed(&s,10000,10000000,0);
    assert(!s.short_wake && fc_frame_can_wait(s,1,0,1));
}

int main(void) {
    check_raw_clock();
    assert(FC_FRONT_WAIT_MS==1);
    /* Independent deadline check in thirds of a millisecond. Tick
       counters wrap, including across zero during a normal wait. */
    for (uint32_t t=0;t<0x10000;t++) {
        uint32_t previous=0xfffffffeu;
        uint32_t elapsed=(previous+t)-previous;
        assert(fc_frame_early(elapsed)==(t<=5));
        if (fc_frame_early(elapsed)) assert((8-(t+1))*10>=20);
    }
    assert(!fc_frame_early(0x80000000u) && !fc_frame_early(UINT32_MAX));

    FcWaitSamples samples={0};
    assert(!fc_frame_can_wait(samples,1,0,1));
    preflight(&samples,15625); /* coarse clock */
    assert(!fc_frame_can_wait(samples,1,0,1));
    preflight(&samples,0);     /* missing measurement */
    assert(!fc_frame_can_wait(samples,1,0,1));
    preflight(&samples,3500);
    for (unsigned i=0;i<8;i++) {
        assert(fc_frame_can_wait(samples,i&1,i&2,i&4)==(i==5));
    }
    for (unsigned i=0;i<1000;i++) fc_frame_wait_observed(&samples,1000,1000000,0);
    assert(samples.live_waits==0 && samples.suspensions==0);
    assert(fc_frame_can_wait(samples,1,0,1));
    for (unsigned i=0;i<12;i++) fc_frame_wait_observed(&samples,1100,1000000,1);
    assert(fc_frame_can_wait(samples,1,0,1));
    fc_frame_wait_observed(&samples,3501,1000000,1);
    assert(samples.live_waits==13 && samples.suspensions==1);
    assert(!fc_frame_can_wait(samples,1,0,1));

    /* Returning to menus allows recovery. A single slow sample restarts
       the entire warmup, even in the middle of otherwise fast samples. */
    for (unsigned i=0;i<25;i++) fc_frame_wait_observed(&samples,1000,1000000,0);
    fc_frame_wait_observed(&samples,8000,1000000,0);
    preflight(&samples,1000);
    assert(fc_frame_can_wait(samples,1,0,1));
    fc_frame_wait_observed(&samples,0,1000000,1);
    assert(samples.live_waits==14 && samples.suspensions==2);
    assert(!fc_frame_can_wait(samples,1,0,1));
    return 0;
}
