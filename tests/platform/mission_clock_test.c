#include "platform/mission_clock.h"
#include <assert.h>

int main(void) {
    const uint64_t base=0x187654321ull;
    FcMissionClock clock,other;
    assert(fc_clock_start(&clock,base)==0x7654321);
    assert(fc_clock_start(&other,0x80000000ull)==0);
    assert(fc_play_ticks(&clock,base)==0);
    assert(fc_real_ticks(&clock,base+26666)==7);
    assert(fc_play_ticks(&clock,base+26667)==8);
    assert(fc_play_ticks(&clock,base+80000)==24);

    fc_clock_pause(&clock,base+80000);
    fc_clock_resume(&clock,base+180000);
    assert(fc_play_ticks(&clock,base+180000)==24);
    assert(fc_real_ticks(&clock,base+180000)==54);
    fc_clock_seek(&clock,base+200000,0);
    assert(fc_play_ticks(&clock,base+200000)==0);
    assert(fc_play_ticks(&clock,base+226667)==8);
    fc_clock_seek(&clock,base+230000,-3);
    assert(fc_play_ticks(&clock,base+230000)==(uint32_t)-3);
    assert(fc_play_ticks(&clock,base+240000)==0);
    assert(fc_real_ticks(&clock,base+240000)==72);
    assert(fc_play_ticks(&other,0x80000000ull+1000000)==300);

    /* Folding either pair of factors into one constant changes the
       answer by a tick at this timestamp. Check each direction. */
    fc_clock_seek(&clock,26667,5);
    assert(fc_play_ticks(&clock,26667)==4);
    fc_clock_seek(&clock,26667,9);
    assert(fc_play_ticks(&clock,26667)==9);

    for (unsigned i=1;i<=3750;i++) {
        uint64_t due=(i*80000ull+2)/3;
        assert(fc_play_ticks(&other,0x80000000ull+due-1)==8*i-1);
        assert(fc_play_ticks(&other,0x80000000ull+due)==8*i);
    }
    return 0;
}
