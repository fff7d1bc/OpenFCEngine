/* Standalone checks for the six motion classes. No actor, image or stack. */
#include <assert.h>
#include <limits.h>
#include "gameplay/actors/native_moving_platform.h"
#include "gameplay/combat/native_combat.h"

static void modes_and_commands(void) {
    const FcPlatformMotion expected[]={FC_PLATFORM_ROTATE,FC_PLATFORM_SLIDE,
        FC_PLATFORM_SLIDE,FC_PLATFORM_RISE,FC_PLATFORM_ROTATE,FC_PLATFORM_ROTATE};
    assert(FC_PLATFORM_MODES==sizeof(expected)/sizeof(*expected));
    assert(FC_PLATFORM_DIRECTION_COMMAND==80 && FC_PLATFORM_SUPPORTS==24);
    assert(FC_PLATFORM_START_FAR==1 && FC_PLATFORM_BOUNCE==2);
    assert(FC_PLATFORM_FLOOR==4 && FC_PLATFORM_REVERSE_START==8 && FC_PLATFORM_PLAYING==4194304);
    for (unsigned raw=0;raw<256;raw++) {
        assert(fc_platform_motion(raw)==(raw<6?expected[raw]:FC_PLATFORM_IDLE));
        assert(fc_platform_bounce(raw)==(raw%2==0));
        assert(fc_platform_reverse_start(raw)==(uint8_t)(257-raw));
        assert(fc_platform_velocity(7,raw)==(raw?7u:(uint32_t)-7));
        assert(fc_platform_velocity((uint32_t)-7,raw)==(raw?(uint32_t)-7:7u));
        assert(fc_platform_velocity(0x80000000u,raw)==0x80000000u);
    }
    assert(fc_platform_motion(256)==FC_PLATFORM_IDLE);
    assert(fc_platform_reverse_start(2)==255 && fc_platform_bounce(2)==1);
    for (int32_t v=-32768;v<=32767;v++) {
        uint32_t whole=(uint32_t)((v<0?-v:v)/300);
        assert(fc_platform_rate((uint32_t)v)==(v<0?0u-whole:whole));
    }
    assert(fc_platform_rate(0x7fffffffu)==7158278);
    assert(fc_platform_rate(0x80000000u)==(uint32_t)-7158278);
}

/* Follow the shortest arc, including the positive half turn. The
   signed step loses its low 16 bits before taking its magnitude. */
static void angles(void) {
    static const int32_t travel[]={0,1,-1,65536,-65536,65535,-65535,65537,-65537,
                                  INT32_MIN,INT32_MAX,134217728,-134217728};
    for (int turn=0;turn<4096;turn++) {
        uint32_t start=(uint32_t)((turn*13+4053)%4096);
        for (unsigned i=0;i<sizeof(travel)/sizeof(*travel);i++) {
            int32_t step=travel[i]/65536;
            if (travel[i]<0 && travel[i]%65536) --step;
            for (unsigned axis=0;axis<3;axis++) {
                unsigned mode=axis?3+axis:0;
                int32_t fixed=(int32_t)start-4096;
                uint32_t target=(40960+(axis?0:fixed)+step)%4096;
                assert(fc_platform_end_angle(mode,(uint32_t)fixed,(uint32_t)travel[i])==target);
                FcPlatformAngles angles=fc_platform_angles(mode,(uint32_t)fixed,target);
                assert(angles.first==(axis?(uint32_t)fixed:target));
                assert(angles.second==(axis==1?target:0));
                assert(angles.third==(axis==2?target:0));
            }
            uint32_t target=(start+turn)%4096,delta,distance,sign;
            int32_t arc=turn<=2048?turn:turn-4096;
            uint32_t span=(uint32_t)(arc<0?-arc:arc);
            int32_t advance=step<0?-step:step;
            if (advance>(int32_t)span) advance=(int32_t)span;
            if (arc<0) advance=-advance;
            uint32_t next=fc_angle_advance(start,target,(uint32_t)travel[i],&delta,&distance,&sign);
            assert(next==(uint32_t)(4096+(int32_t)start+advance)%4096);
            assert(distance==span && delta==(uint32_t)advance && sign==(arc<0?UINT32_MAX:0));
        }
    }
}

static int64_t signed_word(uint32_t n) {
    return n<0x80000000u?(int64_t)n:(int64_t)n-4294967296LL;
}

static void position(void) {
    static const uint32_t values[]={0,1,2,65536,0x7ffffffe,0x7fffffff,0x80000000u,
        0x80000001u,0x80010000u,0x90000007u,0xffff0000u,0xfffffffeu,0xffffffffu};
    unsigned n=sizeof(values)/sizeof(*values);
    for (unsigned p=0;p<n;p++) for (unsigned t=0;t<n;t++) for (unsigned s=0;s<n;s++) {
        uint32_t here=values[p],there=values[t],speed=values[s];
        int64_t side=signed_word(here)-signed_word(there);
        assert(fc_platform_passed(here,there,speed)==(signed_word(speed)<=0?side<0:side>0));
        for (unsigned i=0;i<n;i++) {
            uint32_t proposed=(uint32_t)((uint64_t)here+(uint64_t)speed*values[i]);
            uint32_t residual=(uint32_t)((uint64_t)proposed+4294967296ULL-there);
            FcPlatformLift lift=fc_platform_lift(here,there,speed,values[i]);
            int64_t crossing=signed_word(speed)*signed_word(residual);
            assert(lift.height==(crossing>0?there:proposed));
            assert(lift.difference==residual);
        }
    }
    assert(fc_platform_passed(3,5,0) && !fc_platform_passed(3,3,0));
    assert(fc_platform_lift(3,5,0,1).height==3);
}

int main(void) {
    modes_and_commands();
    angles();
    position();
    return 0;
}
