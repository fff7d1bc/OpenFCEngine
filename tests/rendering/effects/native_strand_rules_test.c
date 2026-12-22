/* Value tests for strand updates. The PC fixtures check conditional
   accesses, register values and the order of child calls. */
#include "rendering/effects/native_strand.h"
#include <assert.h>

#define COUNT(a) (sizeof (a)/sizeof (a)[0])

static void clocks(void) {
    const uint32_t elapsed[]={0,1,2,255,256,0x7fff,0x8000,0xffff,0x10000,
                              0x10001,0x80000000u,UINT32_MAX};
    for (unsigned word=0;word<=UINT16_MAX;word++)
    for (unsigned i=0;i<COUNT(elapsed);i++) {
        uint16_t left=fc_strand_countdown(word,elapsed[i]);
        assert(left==(uint16_t)((int64_t)word-elapsed[i]));
        assert(fc_strand_reload_due(left)==(left>INT16_MAX));

        /* Discard high product bits before rounding toward minus infinity. */
        int64_t product=(uint32_t)((int64_t)word*elapsed[i]);
        if (product>INT32_MAX) product-=INT64_C(4294967296);
        int64_t amount=product/256-(product%256<0);
        assert(fc_strand_decrement(word,elapsed[i])==(uint32_t)amount);
    }
    assert(!fc_strand_reload_due(fc_strand_countdown(7,7)));
    assert(fc_strand_reload_due(fc_strand_countdown(7,8)));
    assert(!fc_strand_reload_due(fc_strand_countdown(0,0x8001)));
}

static void colours(void) {
    const int32_t decrement[]={INT32_MIN,-257,-1,0,1,2,127,254,255,256,INT32_MAX};
    for (int color=1;color<=255;color++)
    for (unsigned i=0;i<COUNT(decrement);i++) {
        int64_t next=(int64_t)color-decrement[i];
        assert(fc_strand_channel(color,decrement[i])==(next<0?0:(uint8_t)next));
    }
}

static void gates(void) {
    const uint32_t draws[]={0,1,2,3,UINT32_MAX-1,UINT32_MAX};
    for (unsigned flags=0;flags<=UINT16_MAX;flags++) {
        enum FcStrandService service=flags&0x1000?FC_STRAND_FREE:
                                     flags&0x0800?FC_STRAND_STEP:FC_STRAND_ARM;
        assert(fc_strand_service(flags)==service);
        assert(fc_strand_should_retire(flags,false)==(flags&1));
        assert(!fc_strand_should_retire(flags,true));
        assert(fc_strand_refresh_row(flags,false));
        assert(fc_strand_refresh_row(flags,true)==!(flags&0x2000));
        for (unsigned i=0;i<COUNT(draws);i++) {
            unsigned veto=fc_strand_draw_veto(draws[i]);
            assert((flags&veto)==(draws[i]%2?0:flags&2));
        }
    }
}

static void repeats(void) {
    const uint16_t modes[]={0,1,2,3,0x8002,0xa800,0x7ffe,0xffff};
    for (unsigned i=0;i<COUNT(modes);i++)
    for (int count=INT8_MIN;count<=INT8_MAX;count++) {
        FcStrandRepeat row=fc_strand_repeat(modes[i],count);
        assert(row.consumed==(count>0));
        assert(row.remaining==(uint8_t)(count>0?count-1:count));
        assert(row.generate==(count!=1));
        assert(row.flags==(count==1?((modes[i]&0xfffc)|1):modes[i]));
    }
    /* A last repeat stops one row. The next sees the changed flags
       and the same zero count, even on an even draw. */
    FcStrandRepeat first=fc_strand_repeat(0x8802,1);
    assert(!first.generate && first.flags==0x8801 && !first.remaining);
    assert(!(first.flags&fc_strand_draw_veto(2)));
    FcStrandRepeat next=fc_strand_repeat(first.flags,first.remaining);
    assert(next.generate && !next.consumed && next.flags==first.flags);
    assert(fc_strand_should_retire(next.flags,false));
    assert(fc_strand_service(next.flags)==FC_STRAND_STEP);
    assert(fc_strand_service(next.flags|FC_STRAND_MARKED)==FC_STRAND_FREE);
}

int main(void) {
    clocks();
    colours();
    gates();
    repeats();
    return 0;
}
