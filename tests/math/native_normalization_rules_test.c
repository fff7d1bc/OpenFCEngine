/* Integer direction and distance rules. Rebuild the packed table from
   scratch. Exact vectors pin quantization, signed shifts and wraparound
   independent of any loaded map or desktop runtime. */
#include <assert.h>
#include <stddef.h>
#include "math/native_math.h"
#include "math/native_vector.h"

static uint16_t roots[FC_ROOT_COUNT];

static void table(void) {
    fc_build_norm_table(roots);
    /* Each packed interval must contain the exact square root. Check
       both ends by squaring, independently of the builder's rounding. */
    for (unsigned i=0;i<FC_ROOT_COUNT;i++) {
        uint64_t area=(uint64_t)(UINT32_MAX/(i?i:1))<<16;
        uint64_t mantissa=roots[i]>>5;
        unsigned shift=roots[i]&31;
        assert(mantissa>=1024 && shift>=9 && shift<=13);
        uint64_t low=mantissa<<shift,high=(mantissa+1)<<shift;
        assert(low*low<=area && high*high>area);
    }
    assert(roots[0]==0xffed && roots[1]==0xffed && roots[2]==0xb50d);
    assert(roots[511]==0xb529 && roots[512]==0xb509 && roots[1023]==0x8009);
    const uint32_t cases[][2]={
        {0,0xffe000},{1,0xffe000},{2,0xb50000},{3,0x93c000},
        {511,0xb5200},{512,0xb5000},{1023,0x80000},{1024,0x7ff00},
        {1025,0x7ff00},{2047,0x5a900},{2048,0x5a800},
        {4095,0x40000},{4096,0x3ff80},{65535,65536},{65536,65504},
        {65537,65504},{0x40000000,511},{INT32_MAX,362}
    };
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++)
        assert(fc_inverse_root(cases[i][0],roots)==cases[i][1]);
    /* Each change of exponent can discard a pair of low bits. */
    for (unsigned bit=0;bit<=30;bit++) {
        uint32_t power=1u<<bit;
        for (uint32_t x=power-1;x<=power+1;x++) {
            uint32_t index=x;
            unsigned pairs=0;
            while (index>=FC_ROOT_COUNT) {
                index/=4;
                ++pairs;
            }
            uint16_t packed=roots[index];
            uint32_t base=(uint32_t)(packed/32)<<(packed%32);
            assert(fc_inverse_root(x,roots)==base/(1u<<pairs));
        }
    }
}

static void direction(FcVector from,FcVector to,int writes) {
    /* Passing no table on a skipped update also checks the absence of a read. */
    assert(fc_normalize(&from,writes?roots:NULL)==writes);
    assert(from.x==to.x && from.y==to.y && from.z==to.z);
}

int main(void) {
    table();
    direction((FcVector){0},(FcVector){0},0);
    direction((FcVector){1,0,0},(FcVector){65504,0,0},1);
    direction((FcVector){-1,0,0},(FcVector){-65504,0,0},1);
    direction((FcVector){0,32768,32768},(FcVector){0,46336,46336},1);
    direction((FcVector){-100,51,-1},(FcVector){-58400,29784,-584},1);
    direction((FcVector){196608,-262144,0},(FcVector){39312,-52416,0},1);
    direction((FcVector){65536,-65537,3},(FcVector){46336,-46337,2},1);
    /* Wrapping differences make the ordering of INT32_MIN observable. */
    direction((FcVector){INT32_MIN,0,0},(FcVector){-65504,0,0},1);
    direction((FcVector){0,INT32_MIN,0},(FcVector){0,INT32_MIN,0},0);
    direction((FcVector){0,0,INT32_MIN},(FcVector){0,0,INT32_MIN},0);
    direction((FcVector){INT32_MAX,INT32_MIN,1},(FcVector){46367,-46368,0},1);
    direction((FcVector){INT32_MIN,INT32_MIN,INT32_MIN},(FcVector){-37824,-37824,-37824},1);

    /* Each negative product floors separately before the wrapping sum. */
    FcDot d=fc_dot((FcVector){1,1,1},(FcVector){-1,-1,-1});
    assert(d.product.x==UINT32_MAX && d.product.y==UINT32_MAX && d.product.z==UINT32_MAX);
    assert(d.sum==0u-3);
    d=fc_dot((FcVector){INT32_MAX,INT32_MAX,INT32_MAX},(FcVector){65536,65536,65536});
    assert(d.sum==INT32_MAX-2);
    assert(fc_distance_value(fc_distance3((FcVector){-100,51,-1}))==113);
    assert(fc_distance_value(fc_distance2(100,50))==112);
    assert(fc_distance_value(fc_distance2(100,51))==112);
    assert(fc_distance_value(fc_distance2(-100,-100))==141);
    return 0;
}
