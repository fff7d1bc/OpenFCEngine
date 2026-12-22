/* Signed scope control, callback route and overflow-safe table rules. */
#include "platform/runtime/native_sehsvc.h"
#include <stdio.h>
#include <limits.h>

static int64_t signed_value(uint32_t x) {
    return x>INT32_MAX?(int64_t)x-INT64_C(0x100000000):(int64_t)x;
}
int main(void) {
    static const uint32_t values[]={0,1,2,7,0xffff,0x7fffffff,0x80000000,0x80000001,0xfffffffe,0xffffffff};
    for (unsigned i=0;i<sizeof values/sizeof *values;++i) {
        uint32_t a=values[i];
        if (sehsvc_filter_result(a)!=(signed_value(a)>0)-(signed_value(a)<0)) return 1;
        for (unsigned j=0;j<sizeof values/sizeof *values;++j) {
            uint32_t b=values[j];
            if (sehsvc_before(a,b)!=(signed_value(a)<signed_value(b))) return 2;
            if (sehsvc_slot(a,b)!=(uint32_t)(a+UINT64_C(12)*b)) return 3;
        }
    }
    static const uint32_t reasons[]={0x82,0x83,0x86,0x81,0x84,0x8a,0x85};
    static const uint32_t calls[]={0x47d173,0x47d0c3,0x47d19f,0x47d0ef,0x47d11b,0x47d1cb,0x47d147};
    for (unsigned i=0;i<65536;i++) {
        if (sehsvc_unwinding(i)!=((i/2)%4!=0)) return 4;
        SehSignalRoute rt=sehsvc_float_route(0xc0000000u+i);
        unsigned n=i-0x8d;
        if (rt.reason!=(n<7?reasons[n]:0) || rt.site!=(n<7?calls[n]:0x47d1cb)) return 5;
    }
    puts("10 dispositions, 100 range and slot pairs, 65536 signal routes and unwind flags");
    return 0;
}
