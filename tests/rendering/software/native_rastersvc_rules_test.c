/* Portable tests need neither original inputs nor the guest runtime. */
#include "rendering/software/native_rastersvc.h"
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>

/* Raster boundaries are rounded under the guest's x87 control word.
   Test either side of a tie as well as the exact half. */
static void check_coordinate(double x,uint32_t nearest,uint32_t down,
                             uint32_t up,uint32_t toward_zero) {
    assert(fc_raster_integer(x,0x007f)==nearest);
    assert(fc_raster_integer(x,0x047f)==down);
    assert(fc_raster_integer(x,0x087f)==up);
    assert(fc_raster_integer(x,0x0c7f)==toward_zero);
}

static void test_coordinates(void) {
    const uint32_t invalid=0x80000000u;
    check_coordinate(0.0,0,0,0,0);
    check_coordinate(-0.0,0,0,0,0);
    check_coordinate(DBL_MIN,0,0,1,0);
    check_coordinate(-DBL_MIN,0,UINT32_MAX,0,0);
    for (int n=-4;n<=4;n++) {
        double tie=n+0.5;
        uint32_t low=(uint32_t)n,high=low+1;
        uint32_t even=(low&1)?high:low;
        uint32_t truncated=n<0?high:low;
        check_coordinate(nextafter(tie,-INFINITY),low,low,high,truncated);
        check_coordinate(tie,even,low,high,truncated);
        check_coordinate(nextafter(tie,INFINITY),high,low,high,truncated);
    }
    check_coordinate(2147483647.,INT32_MAX,INT32_MAX,INT32_MAX,INT32_MAX);
    check_coordinate(2147483647.5,invalid,INT32_MAX,invalid,INT32_MAX);
    check_coordinate(-2147483647.5,invalid,invalid,0x80000001u,0x80000001u);
    check_coordinate(-2147483648.,invalid,invalid,invalid,invalid);
    check_coordinate(-2147483648.5,invalid,invalid,invalid,invalid);
    check_coordinate(2147483648.,invalid,invalid,invalid,invalid);
    check_coordinate(INFINITY,invalid,invalid,invalid,invalid);
    check_coordinate(-INFINITY,invalid,invalid,invalid,invalid);
    check_coordinate(NAN,invalid,invalid,invalid,invalid);
}

int main(void) {
    uint32_t uv=fc_raster_uv(0x12345678,0x89abcdef);
    assert(uv==0xabcd3456u);
    assert(fc_raster_index(uv)==0xab34);
    assert(fc_raster_pair(0xffffu,1)+1==0x20000u);
    FcRasterShade next=fc_raster_shade(0xfffffff0u,254,0x20,1);
    assert(next.carry==1 && next.bank==0 && next.fraction==16);
    next=fc_raster_shade(0xff,255,1,1);
    assert(next.carry==0 && next.bank==0 && next.fraction==256);
    /* Green bit 5 triggers the half mix on a 565 surface and participates
       in the sum. The 555 surface uses the high bit as a marker only. */
    assert(fc_raster_mixed(32,1) && !fc_raster_mixed(32,0));
    assert(!fc_raster_mixed(0x8000,1) && fc_raster_mixed(0x8000,0));
    assert(fc_raster_half(32,32,1)==32);
    assert(fc_raster_half(0xffff,0xffff,0)==0x7fff);
    assert(fc_raster_half(0xffff,0xffff,1)==0xffff);
    assert(fc_raster_half(0xffff,0,1)==0x7bef);
    for (unsigned w=0;w<2;w++) {
        uint32_t mask=w?0xffdf:0x7fff;
        for (uint32_t p=0;p<=0xffff;p++) {
            FcRasterChannels channels=fc_raster_split(p,w);
            assert(fc_raster_pack(channels,w)==(p&mask));
            assert(fc_raster_combine(p,channels,w,1)==0);
            assert(fc_raster_combine(p,(FcRasterChannels){63,32,31},w,0)==mask);
        }
    }
    test_coordinates();
    assert(fc_raster_precision(16777217.,0x7f)==16777216.);
    assert(fc_raster_precision(16777217.,0x27f)==16777217.);
    assert(fc_raster_precision(16777217.,0x87f)==16777218.);
    assert(fc_raster_precision(-16777217.,0x47f)==-16777218.);
    assert(fc_raster_precision(-16777219.,0xc7f)==-16777218.);
    assert(fc_raster_precision(-0.,0x7f)==0 && signbit(fc_raster_precision(-0.,0x7f)));
    for (unsigned base=0;base<32;base++) for (unsigned gain=0;gain<64;gain++) {
        unsigned add=base+gain>31?31:base+gain;
        unsigned subtract=gain>base?0:base-gain;
        assert(fc_raster_saturate(base,gain,0)==add);
        assert(fc_raster_saturate(base,gain,1)==subtract);
    }
    puts("raster rules passed");
    return 0;
}
