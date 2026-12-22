/* Ground movement tables in mode order, independently of saved labels. */
#include "gameplay/player/native_locomotion.h"
#include <assert.h>
#include <limits.h>
#include <stddef.h>

#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
static void profiles(void) {
    static const int clip[]={0,6,7,8,9,1,2,10,11,3,4,4,0,8,8,17,17,17,5};
    static const int thrust[]={0,40960,-40960,98304,-98304,-40960,40960,-65536,65536,
                               0,0,0,0,98304,0,0,262144,0,0};
    static const unsigned inherited[]={0,42,0x80000000u,UINT32_MAX};
    assert(FC_WALK_MODE_COUNT==COUNT(clip));
    for (unsigned mode=0;mode<256;++mode)
    for (unsigned i=0;i<COUNT(inherited);++i) {
        uint32_t previous=inherited[i];
        FcWalkProfile p=fc_walk_profile(mode,previous);
        assert(p.clip==(mode<19 ? clip[mode] : 0));
        assert(p.brake==(mode==0 || mode==9 || mode==18));
        assert(p.lateral==(mode>4 && mode<9));
        assert(p.thrust==(mode<19 && thrust[mode] ? (uint32_t)thrust[mode] : previous));
        assert(p.delay==(mode==11 ? 10 : 0));
        assert(p.advance_to==(mode==11 || mode==13 || mode==16 ? mode+1 : 0));
        for (unsigned boost=0;boost<2;++boost) {
            uint32_t lift=0;
            if (mode==11) lift=boost ? 655360 : 491520;
            if (mode==13) lift=boost ? 546133 : 409600;
            if (mode==16) lift=boost ? 480597 : 360448;
            assert(p.lift[boost]==lift);
        }
    }
}

static void transitions(void) {
    for (unsigned flags=0;flags<256;++flags) {
        assert(fc_walk_air_lift(flags)==(flags&8 ? 0u : 117964u));
        assert(fc_walk_impact_limit(flags)==(flags&16 ? 524288u : 327680u));
    }
    for (unsigned mode=0;mode<256;++mode)
    for (unsigned raw=0;raw<256;++raw)
    for (unsigned flags=0;flags<8;++flags)
    for (unsigned lock=0;lock<2;++lock)
    for (unsigned held=0;held<2;++held) {
        uint32_t request=0xffff0000u|raw;
        FcWalkChange change=fc_walk_change(mode,request,flags,lock,held?255:0);
        bool accept=false,clear=false;
        if (lock) {
            if (flags&2) {
                clear=true;
                accept=raw%32!=0;
            }
        } else if (raw%32==mode) accept=true;
        else if (held || (flags&2)) clear=true;
        else accept=true;
        assert(change.consume_landing==clear && change.commit==accept);
    }
}

static void thresholds(void) {
    const int32_t levels[]={INT32_MIN,INT32_MIN+819,-1000,-819,-1,0,1,818,819,820,
                            INT32_MAX-819,INT32_MAX};
    for (size_t y=0;y<COUNT(levels);++y)
    for (size_t floor=0;floor<COUNT(levels);++floor) {
        int64_t gap=(int64_t)levels[y]-levels[floor];
        assert(fc_walk_above_floor((uint32_t)levels[y],(uint32_t)levels[floor])==
               (gap>=819 && gap<=INT32_MAX));
    }
}

int main(void) {
    profiles();
    transitions();
    thresholds();
    return 0;
}
