/* Independent edge probes for the scalar rules used in both frame paths. */
#include "gameplay/native_viewloop.h"
#include <assert.h>
#include <stdio.h>

static int64_t signed32(uint32_t x) {
    return x>>31?(int64_t)x-INT64_C(4294967296):x;
}

int main(void) {
    const uint32_t times[]={0,1,2,17,60,0x1ffff,0x7fffffffu,0x80000000u,0xffffffedu,UINT32_MAX};
    for (unsigned j=0;j<sizeof times/sizeof *times;j++) {
        uint32_t t=times[j];
        int64_t dt=signed32(t);
        assert(vl_half_time(t)==(uint32_t)(dt/2));
        for (unsigned h=0;h<65536;h++) {
            int64_t signed_short=h<32768?(int)h:(int)h-65536;
            int64_t fade=signed32((uint32_t)(signed_short-dt-(dt/2)));
            assert(vl_decay((uint32_t)signed_short,t)==(fade>0?(uint32_t)fade:0));
            assert(vl_xstep(h,t)==(uint32_t)(signed_short*dt*4));
            assert(vl_half(t,h)==(t&0xffff0000u)+h);
            assert(vl_low(t,h)==(t&0xffffff00u)+(h%256));
        }
    }
    for (uint32_t d=0;d<120000;d++) {
        uint32_t power=360;
        if (d>=0x1c800) power=0;
        else if (d>24576) power-=((d-24576)/256);
        assert(vl_flash_power(d)==power);
    }
    assert(vl_flash_power(UINT32_MAX)==360);
    assert(vl_flash_power(0x7fffffffu)==0);
    for (unsigned level=0;level<65536;level++)
        assert(vl_shade(level)==(level<256?level/2:127));
    assert(vl_packed(0xffe1,0x77,0x46aa)==0xaa77e100u);
    assert(vl_notice_x(1,1)==12 && vl_notice_x(0,1)==38);
    assert(vl_notice_x(1,0)==114 && vl_notice_x(0,0)==120);
    assert(vl_notice_color(30)==1 && vl_notice_color(95)==12);
    assert(!vl_freeze_local(1,UINT32_MAX) && !vl_freeze_local(0,0x40));
    assert(vl_freeze_local(0,0x80000000u));
    puts("65536 speeds, 10 deltas, 120000 distances, both notice layouts");
    return 0;
}
