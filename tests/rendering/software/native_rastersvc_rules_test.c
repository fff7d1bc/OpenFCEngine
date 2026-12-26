/* Portable tests need neither original inputs nor the guest runtime. */
#include "rendering/software/native_rastersvc.h"
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Compare the complete buffer, including both guards, with the scalar
   span. Each destination replaces the low word of the red accumulator. */
static void check_add_row(unsigned offset,uint32_t count,uint32_t gb,uint32_t red,
                          uint32_t gb_step,uint32_t red_step) {
    _Alignas(uint16_t) uint8_t actual[16+1+2*640+16];
    uint8_t expected[sizeof actual];
    for (unsigned i=0;i<sizeof actual;i++) actual[i]=(uint8_t)(67*i+32);
    memcpy(expected,actual,sizeof actual);
    fc_raster_add_rgb565(actual+offset,count,gb,red,gb_step,red_step);
    for (uint32_t i=0;i<count;i++) {
        uint8_t *p=expected+offset+2*i;
        uint16_t old;
        memcpy(&old,p,sizeof old);
        FcRasterChannels gain={(gb>>10)&63u,gb>>26,red>>26};
        uint16_t color=(uint16_t)fc_raster_combine(old,gain,1,0);
        memcpy(p,&color,sizeof color);
        gb+=gb_step;
        red=((red&0xffff0000u)|old)+red_step;
    }
    assert(!memcmp(actual,expected,sizeof actual));
}

static void test_add_rows(void) {
    for (unsigned offset=16;offset<=17;offset++) {
        for (unsigned n=0;n<=33;n++) {
            check_add_row(offset,n,0,0,0,0);
            /* The first blue carry raises green. Red falls through zero. */
            check_add_row(offset,n,0x03ffffffu,0x04000000u,1,0xfc000000u);
            check_add_row(offset,n,0x010003ffu,0x12340000u,0x0b830769u,0x04a70000u);
        }
        check_add_row(offset,639,0,0,0xfc00f800u,0x03450000u);
        check_add_row(offset,640,UINT32_MAX,0xffff0000u,0,0);
    }
}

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
    test_add_rows();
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
