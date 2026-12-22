/* Countdown lighting without the guest machine, game data or a renderer. */
#include "rendering/effects/native_lighting.h"
#include <assert.h>
#include <stdlib.h>

/* Use a triangular wave and floor division as independent references.
   The signed 32-bit accumulator wraps before division, even at shift 31. */
static uint32_t brightness(int folded,unsigned base,unsigned shift) {
    int64_t unit=INT64_C(1)<<(shift%32);
    int64_t sum=(uint32_t)(base*unit+folded);
    if (sum>INT32_MAX) sum-=INT64_C(1)<<32;
    return (uint32_t)(sum/unit-(sum%unit<0));
}

int main(void) {
    const uint8_t bases[]={0,1,127,128,254,255};
    const uint8_t wrapped[]={32,63,64,127,128,255};
    for (unsigned s=0;s<32+sizeof wrapped;s++) {
        unsigned shift=s<32?s:wrapped[s-32];
        for (unsigned b=0;b<sizeof bases;b++) {
            for (unsigned r=0;r<256;r+=4) for (unsigned p=0;p<256;p++) {
                /* Stagger the peaks to distinguish all four lanes while
                   covering every pair of remaining and peak bytes. */
                FcGridSamples cells;
                for (unsigned i=0;i<4;i++) {
                    cells.remaining[i]=(uint8_t)(r+i);
                    cells.peak[i]=(uint8_t)(p+83*i);
                }
                FcGridLevels levels=fc_grid_countdown(cells,bases[b],shift);
                for (unsigned i=0;i<4;i++) {
                    int peak=cells.peak[i];
                    int folded=peak-abs(cells.remaining[i]-peak);
                    assert(levels.folded[i]==(uint32_t)folded);
                    assert(levels.brightness[i]==brightness(folded,bases[b],shift));
                }
            }
        }
    }
}
