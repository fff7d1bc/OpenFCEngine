/* Independent signed arithmetic with a wide, non-wrapping reference. */
#include <assert.h>
#include "math/native_integer.h"
#include "math/native_angles.h"
#include "rendering/software/native_drawpacket.h"
#include "math/native_vector.h"

/* Use division and floor correction so that a signed shift, a narrow
   multiply or rounding toward zero in the engine cannot hide here. */
static void check_product(uint32_t left,uint32_t right) {
    int64_t a=left,b=right;
    if (left>INT32_MAX) a-=INT64_C(1)<<32;
    if (right>INT32_MAX) b-=INT64_C(1)<<32;
    int64_t product=a*b;
    int64_t result=product/65536-(product%65536<0);
    assert(fc_fixed_product(left,right)==(uint32_t)result);
}

static void check_word(uint32_t bits) {
    int64_t value=bits;
    if (value>INT32_MAX) value-=INT64_C(1)<<32;
    uint32_t size=(uint32_t)(value<0?-value:value);
    assert(fc_magnitude32(bits)==size && fc_angle_magnitude(bits)==size);
    for (unsigned shift=0;shift<32;shift++) {
        int64_t unit=INT64_C(1)<<shift;
        int64_t quotient=value/unit;
        if (value%unit<0) --quotient;
        uint32_t expected=(uint32_t)quotient;
        assert(fc_asr32(bits,shift)==expected);
        assert(fc_shift_signed(bits,shift)==expected);
        assert(fc_dp_asr(bits,shift)==expected);
        assert(fc_dp_asr(bits,shift+32)==expected);
        assert(fc_dp_asr(bits,0xffffffe0u+shift)==expected);
    }
}

int main(void) {
    const uint32_t edges[]={0,1,-1,65535,65536,65537,-65535,-65536,-65537,
                            INT32_MIN,INT32_MAX,0x80000001u};
    for (unsigned i=0;i<sizeof edges/sizeof *edges;i++)
        for (unsigned j=0;j<sizeof edges/sizeof *edges;j++)
            check_product(edges[i],edges[j]);
    check_word(0);
    check_word(UINT32_MAX);
    for (unsigned n=0;n<32;n++) {
        uint32_t bit=1u<<n;
        for (unsigned edge=0;edge<3;edge++) {
            check_word(bit+edge-1);
            check_word(0u-bit+edge-1);
        }
    }
    uint32_t sample=0x2184735a;
    for (unsigned i=0;i<16384;i++) {
        uint32_t other=sample;
        sample=1664525u*sample+1013904223u;
        check_word(sample);
        check_product(sample,other);
        check_product(sample,sample);
    }
    return 0;
}
