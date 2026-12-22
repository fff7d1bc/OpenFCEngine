#include "ui/native_localsvc.h"
#include <assert.h>

int main(void) {
    for (unsigned byte=0;byte<256;byte++) {
        assert(localsvc_low(0xef2416a9u,byte+0x10000u)==0xef241600u+byte);
        assert(localsvc_ready(byte)==((byte/16)%2));
        assert(!localsvc_ready(0x80000000u+byte));
        for (unsigned old=0;old<256;old++)
            assert((old&localsvc_clear_mask(byte))==(old&~byte&~4u));
        assert(localsvc_receivable(byte,0)==(byte>3));
        assert(!localsvc_receivable(byte,1));
    }
    assert(localsvc_is_retry(0x8877001eu));
    assert(!localsvc_is_retry(0x8877001du));
    assert(!localsvc_is_retry(0x8007000eu));
    /* Cover both sides of each 60*tick wrap within a full timeGetTime cycle. */
    for (uint64_t i=0;i<61;i++) for (int j=-1050;j<=1050;j++) {
        uint32_t sample=(uint32_t)((i<<32)/60u)+(uint32_t)j;
        LocalSessionClock r=localsvc_clock(sample);
        assert(r.scaled==(uint32_t)((uint64_t)sample*60));
        assert(r.ticks==r.scaled/1000u);
        assert(r.reciprocal_hi/64u==r.ticks);
    }
    return 0;
}
