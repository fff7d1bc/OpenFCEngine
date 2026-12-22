/* Pure boundary rules, independent of the sparse x86 fixture transport. */
#include "gameplay/missions/native_missionlife.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    for (uint32_t n=0;n<65536;n++) {
        uint32_t reported=(n<4096 ? n : (n*2654435761u)^0xa56c330cu);
        int32_t product=(int32_t)((uint64_t)reported*200);
        int32_t count=product/1024;
        MSProgress m=ms_meter(reported);
        assert(m.bias==(product<0 ? 1023u : 0u));
        assert(m.scaled==(uint32_t)(count<0 ? 0 : count));
        assert(m.pixels==(uint32_t)(count<0 ? 0 : count>200 ? 200 : count));

        uint32_t step=(n&3)+1;
        uint32_t old=0xdead0000u|(n/4);
        assert(ms_cheat_digit(old,step)==((old<<2)|(step-1)));
        assert(ms_low(old,n)==((old&0xffffff00u)|(n%256)));
    }
    for (uint32_t n=0;n<256;n++) {
        assert(ms_guide_ticks(0xdc00u+n)==n*5);
        assert(ms_wait_for_clock(n,0)==(n<8));
        assert(ms_wait_for_clock(n,0xfffffffcu)==(n<4));
        assert(ms_at_limit(ms_guide_ticks(n))==(n>=12));
    }
    assert(ms_wait_for_clock(0x80000000u,0));
    /* A frame sampled 17 units late advances by 17, even if it wraps. */
    assert(!ms_wait_for_clock(0x10,UINT32_MAX) && !ms_at_limit(17));
    assert(FC_MISSION_MIN_STEP==8 && FC_MISSION_MAX_STEP==60 && ms_at_limit(61));
    assert(!ms_wait_for_clock(0x7fffffffu,0));
    assert(!ms_at_limit(59) && ms_at_limit(60));
    assert(ms_at_limit(0x7fffffffu) && !ms_at_limit(0x80000000u));

    const uint32_t known[]={MS_CACT,MS_CATL,MS_CBMP,MS_CCTR,MS_CDCS,MS_CFNT,
            MS_CFUN,MS_CNET,MS_CNON,MS_COBJ,MS_CPTC,MS_CPYR,MS_CSAC,MS_CSFX,
            MS_CSHD,MS_CTIL,MS_CTOS,MS_CWAV,MS_RPNS};
    for (unsigned j=0;j<19;j++) assert(ms_last_key(known[j])==known[j]);
    assert(ms_last_key(0)==MS_CACT);
    assert(ms_last_key(MS_CSFX+1)==MS_CSHD);
    assert(ms_last_key(MS_CTIL-1)==MS_CSHD);
    assert(ms_last_key(MS_CTIL+1)==MS_RPNS);
    assert(ms_last_key(UINT32_MAX)==MS_RPNS);
    puts("65536 progress samples, 65536 command pairs, 256 timings and 19 resource keys");
    return 0;
}
