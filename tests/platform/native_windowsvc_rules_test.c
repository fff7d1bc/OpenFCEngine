/* Bounded scalar checks. No process, driver or message API is called. */
#include "platform/native_windowsvc.h"
#include <assert.h>
#include <stdio.h>

static void check_draw(uint32_t value) {
    int64_t number=value;
    if (number>INT32_MAX) number-=INT64_C(1)<<32;
    if (number<0 && number!=INT32_MIN) number=-number;
    int64_t remainder=number-1000*(number/1000);
    assert(wv_profile_draw(value)==(uint32_t)remainder);
}

static void check_profile_sequence(void) {
    const uint32_t first[]={41,18467,6334,26500,19169,15724,11478,29358};
    uint32_t seed=1;
    for (unsigned i=0;i<sizeof first/sizeof *first;i++)
        assert(wv_profile_random(&seed)==first[i]);

    /* Compute the multiplier independently with shifts and subtraction. */
    for (uint32_t upper=0;upper<=65535;upper++) {
        const uint32_t lower[]={0,1,2,0x7fff,0x8000,0x8001,0xfffe,0xffff};
        for (unsigned i=0;i<8;i++) {
            seed=(upper<<16)|lower[i];
            uint32_t term=(seed+(seed+seed*3u)*3u)<<4;
            term=((term+seed)<<8)-seed;
            uint32_t expected=seed+4u*term+0x269ec3u;
            assert(wv_profile_random(&seed)==((expected>>16)%32768u));
            assert(seed==expected);
        }
    }
}

int main(void) {
    check_profile_sequence();
    uint32_t draws=0;
    for (uint32_t i=0;i<65536;i++) {
        check_draw(i);
        check_draw(0u-i);
        check_draw(0x80000000u+i);
        check_draw(0x7fffffffu-i);
        draws+=4;
    }
    printf("524288 profile seeds and %u random residues\n",draws);
    return 0;
}
