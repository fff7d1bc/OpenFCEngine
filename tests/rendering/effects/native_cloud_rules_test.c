/* Value tests for the two particle updates. PC fixtures verify ordered
   reads, writes, call arguments and the distinct register contracts. */
#include "rendering/effects/native_cloud.h"
#include <assert.h>

#define COUNT(a) (sizeof (a)/sizeof (a)[0])

static void lifetimes(void) {
    for (unsigned word=0;word<=UINT16_MAX;word++) {
        unsigned size=word/8192, ticks=word%8192;
        assert(fc_cloud_size(word)==(size?size:1));
        const uint32_t elapsed[]={0,1,ticks-1,ticks,ticks+1,8191,8192,0x8000,
                                  0xe000,0xffff,0x10000,0x80000000u,UINT32_MAX};
        for (unsigned i=0;i<COUNT(elapsed);i++) {
            FcCloudAge a=fc_cloud_age(word,elapsed[i]);
            uint32_t difference=ticks?(uint32_t)((int64_t)ticks-elapsed[i]):0;
            uint16_t low=(uint16_t)difference;
            assert(a.remaining==difference);
            assert(a.expired==(ticks && (!low || low>INT16_MAX)));
            if (!a.expired) assert(a.packed==((size*8192)|low));
        }
    }
    /* A wrapped subtraction can pass the signed test and raise a size
       bit. Reapplying the 13-bit mask would shrink this point. */
    FcCloudAge wrap=fc_cloud_age(0x4001,0xe000);
    assert(!wrap.expired && wrap.packed==0x6001 && fc_cloud_size(wrap.packed)==3);
}

static void colours(void) {
    for (unsigned mode=0;mode<256;mode++) {
        int budget=mode%2, reverse=mode%4==2;
        for (unsigned mask=0;mask<256;mask++) {
            FcCloudTint t=fc_cloud_tint(mode,mask);
            assert(t.mode==(budget?FC_CLOUD_BUDGET:reverse?FC_CLOUD_REVERSIBLE:FC_CLOUD_RGB));
            const int directions[]={t.red,t.green,t.blue};
            for (unsigned i=0;i<3;i++) {
                unsigned lane=1u<<i;
                int expected=reverse?((mask&(lane<<3))?-1:1):!(mask&lane);
                if (budget && i) expected=0;
                assert(directions[i]==expected);
            }
        }
    }
}

static void intervals(void) {
    for (unsigned frame=0;frame<32;frame++)
    for (unsigned cell=0;cell<32;cell++) {
        assert(fc_cloud_tint_due(frame^cell)==(frame%4==cell%4));
        assert(fc_cloud_floor_due(frame^cell)==(frame%8==cell%8));
    }
    const uint32_t elapsed[]={0,1,8,74,75,76,300,16384,16385,65535,0x40000001,UINT32_MAX};
    for (int rate=INT16_MIN;rate<=INT16_MAX;rate++)
    for (unsigned i=0;i<COUNT(elapsed);i++) {
        uint32_t bits=(uint32_t)((int64_t)rate*elapsed[i]*4);
        int64_t product=bits;
        if (bits>INT32_MAX) product-=INT64_C(4294967296);
        FcGlowStep s=fc_cloud_tint_step((uint16_t)rate,elapsed[i]);
        assert(s.amount==(uint32_t)(product/300));
        assert(s.negative_product==(product<0));
    }
}

int main(void) {
    lifetimes();
    colours();
    intervals();
    return 0;
}
