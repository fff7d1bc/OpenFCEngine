/* Independent scalar checks. No executable image, generated C or emulator. */
#include "gameplay/actors/native_gameevents.h"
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
static void socket_headings(void) {
    for (unsigned bits=0;bits<=UINT16_MAX;bits++) {
        FcSocketHeading h=ev_socket_heading((int16_t)bits);
        unsigned limited=bits>=0x8000 && bits<=0xfffd;
        expect(h.limit_yaw,limited,bits,"limit yaw");
        expect(h.home,limited ? 65536-bits : bits,bits,"initial home");
    }
}
static void socket_flags(void) {
    /* Index by the detached bit and control bit 6. Check the net effect
       against the original actor, including pre-existing lock flags. */
    static const struct { unsigned linked,clear_lock,set,clear; } cases[]={
        {1,0,0xa00001,0},       {0,1,0x800000,0x20001},
        {1,1,0xa00000,0x20001}, {0,1,0x800000,0x20001}
    };
    for (unsigned control=0;control<=UINT8_MAX;control++) {
        unsigned k=(control&1)+(control&0x40 ? 2 : 0);
        for (unsigned mask=0;mask<32;mask++) {
            uint32_t actor=(mask&1) | (mask&2 ? 0x20000u : 0) | (mask&4 ? 0x200000u : 0) |
                           (mask&8 ? 0x800000u : 0) | (mask&16 ? ~0xa20001u : 0);
            unsigned input=control+(mask<<8);
            FcSocketFlags f=ev_socket_flags(actor,control);
            expect(f.first,actor|0x800000u,input,"first actor flags");
            expect(f.attached,cases[k].linked,input,"set link flag");
            if (f.attached) expect(f.linked,actor|0xa00000u,input,"linked actor flags");
            expect(f.clear_lock_loss,cases[k].clear_lock,input,"clear lock loss");
            uint32_t last=ev_socket_lock_flags(f.attached ? f.linked : f.first,f.clear_lock_loss);
            expect(last,(actor|cases[k].set)&~cases[k].clear,input,"final actor flags");
        }
    }
}
static void inspect(uint32_t word,int16_t scale) {
    int64_t x=(int32_t)word;
    expect(fc_magnitude32(word),(uint32_t)(x<0 ? -x : x),word,"magnitude");
    for (unsigned shift=1;shift<=31;shift+=3)
        expect(fc_asr32(word,shift),(uint32_t)floor_shift(x,shift),word,"arithmetic shift");
    expect(ev_endpoint_product(word,(uint32_t)scale),
           (uint32_t)(floor_shift(x,4)*scale),word,"scaled endpoint");
    /* Independently check the high product and sign correction observed
     * on PC. 0x964fda6d * 218 = 2^39 + 210. The largest extra term over
     * signed 32-bit inputs is 210/256, below one remainder unit. */
    int64_t rounded=floor_shift(x*INT64_C(0x964fda6d),39);
    rounded+=rounded<0;
    expect(ev_socket_rate((int32_t)x),(uint32_t)floor_shift(rounded,4),word,"socket rate");
}
int main(void) {
    socket_headings();
    socket_flags();
    uint32_t seed=0x9ca4f99au;
    for (unsigned i=0;i<65536;i++) {
        int32_t n=(int16_t)i;
        inspect((uint32_t)n,32767);
        inspect((uint32_t)(n*218-1),-32768);
        inspect((uint32_t)(n*218),1);
        inspect((uint32_t)(n*218+1),-1);
        inspect(0x80000000u+i,(int16_t)i);
        inspect(0x7fffffffu-i,(int16_t)i);
        seed=seed*1664525u+1013904223u;
        inspect(seed,(int16_t)i);
    }
    puts("458752 scalar cases");
    return 0;
}
