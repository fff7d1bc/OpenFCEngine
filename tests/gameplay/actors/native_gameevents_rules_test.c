/* Independent scalar checks. No executable image, generated C or emulator. */
#include "math/native_integer.h"
#include <stdio.h>
#include <stdlib.h>

static int64_t floor_shift(int64_t v,unsigned bits) {
    int64_t factor=INT64_C(1)<<bits;
    return v>=0 ? v/factor : -((-v+factor-1)/factor);
}
static void expect(uint32_t value,uint32_t expected,uint32_t input,const char *label) {
    if (value==expected) return;
    fprintf(stderr,"%s(%08x) expected %08x got %08x\n",label,input,expected,value);
    exit(1);
}
static void inspect(uint32_t word) {
    int64_t x=(int32_t)word;
    expect(fc_magnitude32(word),(uint32_t)(x<0 ? -x : x),word,"magnitude");
    for (unsigned shift=1;shift<=31;shift+=3)
        expect(fc_asr32(word,shift),(uint32_t)floor_shift(x,shift),word,"arithmetic shift");
}
int main(void) {
    uint32_t seed=0x9ca4f99au;
    for (unsigned i=0;i<65536;i++) {
        int32_t n=(int16_t)i;
        inspect((uint32_t)n);
        inspect((uint32_t)(n*218-1));
        inspect((uint32_t)(n*218));
        inspect((uint32_t)(n*218+1));
        inspect(0x80000000u+i);
        inspect(0x7fffffffu-i);
        seed=seed*1664525u+1013904223u;
        inspect(seed);
    }
    puts("458752 scalar cases");
    return 0;
}
