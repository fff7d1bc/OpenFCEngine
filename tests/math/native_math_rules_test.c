/* Check both floors by multiplication. No floating-point approximation
   or guest data is required. */
#include "math/native_math.h"
#include <assert.h>

static void bounds(uint32_t value) {
    uint64_t area=(uint64_t)value<<16;
    uint64_t side=fc_root_q16(value);
    assert(side<(UINT64_C(1)<<24));
    assert(side*side<=area && (side+1)*(side+1)>area);

    uint64_t multiplier=fc_reciprocal(value);
    if (!value) assert(multiplier==UINT32_MAX);
    else {
        assert(multiplier*value<=UINT32_MAX);
        assert((multiplier+1)*value>UINT32_MAX);
    }
}

int main(void) {
    assert(fc_root_q16(0)==0 && fc_root_q16(1)==256);
    assert(fc_root_q16(2)==362 && fc_root_q16(UINT32_MAX)==0xffffff);
    assert(fc_reciprocal(1)==UINT32_MAX && fc_reciprocal(2)==0x7fffffff);
    bounds(UINT32_MAX-1);
    bounds(UINT32_MAX);
    for (unsigned bit=0;bit<32;bit++) {
        uint32_t power=UINT32_C(1)<<bit;
        bounds(power-1);
        bounds(power);
        bounds(power+1);
    }
    /* Every positive square that fits in 32 bits and its neighbors. */
    for (uint32_t n=1;n<=UINT16_MAX;n++) {
        uint32_t square=n*n;
        assert(fc_root_q16(square)==256*n);
        bounds(square-1);
        bounds(square);
        bounds(square+1);
    }
    return 0;
}
