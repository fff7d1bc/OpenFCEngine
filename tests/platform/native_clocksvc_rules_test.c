/* CPU-only arithmetic checks. No real timer is sampled. */
#include "platform/native_clocksvc.h"
#include <assert.h>
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int64_t signed64(uint64_t u) {
    if (u<=INT64_MAX) return (int64_t)u;
    return -(int64_t)(UINT64_MAX-u)-1;
}
static void check_raw(uint64_t bits) {
    int64_t exact=signed64(bits);
    volatile double value=(double)exact;
    double raw=clocksvc_counter((uint32_t)(bits>>32),(uint32_t)bits,0x1p32);
    assert(value==raw);
    assert(clocksvc_chop(raw,exact)==exact);
    if (raw>=-0x1p63 && raw<0x1p63) assert(clocksvc_chop(raw,0)==(int64_t)raw);
    else assert(clocksvc_chop(raw,0)==INT64_MIN);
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
        /* Signed test intervals keep their fractional parts. Also guard
           against using a precomputed tick rate for the two scales. */
        int64_t value=signed64(bits)/INT64_C(65536);
        double x=(double)value+0.625;
        assert(clocksvc_chop(x,value+1)==value+(value<0));
        assert(clocksvc_chop(-x,0)==-(value+(value<0)));
        volatile double first=x*3.;
        volatile double result=first*0.0001;
        double timed=clocksvc_product(x,3.,0.0001);
        assert(timed==result);
        if (timed!=x*0.0003) ++split;
    }
    assert(split>10000);
    assert(clocksvc_chop(clocksvc_product(26666.,3.,1e-4),0)==7);
    assert(clocksvc_chop(clocksvc_product(26667.,3.,1e-4),0)==8);
    assert(clocksvc_chop(0x1p63,0)==INT64_MIN);
    assert(clocksvc_chop(-0x1.0000000000001p63,0)==INT64_MIN);
    assert(clocksvc_chop(0x1p63,INT64_MAX)==INT64_MAX);
    assert(clocksvc_chop(-0x1p63,INT64_MIN)==INT64_MIN);
    assert(clocksvc_chop(-1.875,1)==-1 && clocksvc_chop(1.875,-1)==1);
    assert(clocksvc_chop(nextafter(1.,0.),0)==0 && clocksvc_chop(-0.,0)==0);
    assert(fegetround()==mode);
    printf("262144 signed raw counters, 524288 fractional casts, 262144 ordered scales\n");
    return 0;
}
