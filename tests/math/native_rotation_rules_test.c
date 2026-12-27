/* Synthetic tables keep the direction rules independent of the startup image. */
#include "math/native_euler.h"
#include <assert.h>
#include <stddef.h>

static uint16_t wave[1025];

/* Reflect a triangular wave into the negative half turn. */
static uint32_t triangle(unsigned phase) {
    unsigned p=phase&2047;
    uint32_t magnitude=64u*(p>1024 ? 2048-p : p);
    return phase&2048 ? 0u-magnitude : magnitude;
}

static void check_wave(void) {
    for (unsigned i=0;i<4096;i++) {
        uint32_t phase=0xfffff000u+i,s,c;
        fc_sincos(phase,wave,&s,&c);
        assert(s==triangle(i) && c==triangle(i+1024));
        assert(fc_sine_value(phase,wave)==s);
        fc_sincos(i,wave,&s,&s);
        assert(s==c);
    }
}

static void check_bearings(void) {
    uint32_t neighbors[64]={0},*anchor=neighbors+28;
    const int quarter=1<<22;
    /* 4.5 knots into the octant. The short slope is exactly 9. */
    anchor[4]=0x10000;
    anchor[5]=0x20000;
    const int major=65536,minor=18432;
    const struct { int x,y,coarse,fine; } cases[]={
        {major,minor,9,384},{minor,major,55,quarter-384},
        {-major,minor,119,2*quarter-384},{-minor,major,73,quarter+384},
        {major,-minor,-9,-384},{minor,-major,-55,-quarter+384},
        {-major,-minor,-119,-2*quarter+384},{-minor,-major,-73,-quarter-384}
    };
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++) {
        uint32_t x=(uint32_t)cases[i].x,y=(uint32_t)cases[i].y;
        assert(fc_coarse_heading(x,y)==(uint32_t)cases[i].coarse);
        assert(fc_heading(x,y,anchor)==(uint32_t)cases[i].fine);
    }
    assert(fc_heading(0,0,NULL)==0 && fc_coarse_heading(0,0)==0);
    /* Small divisors and the signed comparison at INT_MIN reach beyond
       the usual knots 0 through 16. The values there stay observable. */
    anchor[-16]=23*256;
    anchor[-24]=0u-9*256;
    anchor[20]=37*256;
    anchor[32]=11*256;
    assert(fc_heading(2,2,anchor)==23);
    assert(fc_heading(3,3,anchor)==0u-9);
    assert(fc_heading(5,5,anchor)==37);
    assert(fc_heading(0x80000000u,0x40000000,anchor)==(uint32_t)quarter+11);
    assert(fc_coarse_heading(0x80000000u,0)==64);
}

static FcSinCos sample(unsigned phase) {
    return (FcSinCos){triangle(phase),triangle(phase+1024)};
}

static void check_basis(FcRotationSpace space,unsigned axes) {
    unsigned y=axes&FC_EULER_Y ? 275 : 0;
    unsigned x=axes&FC_EULER_X ? 1932 : 0;
    unsigned z=axes&FC_EULER_Z ? 2048 : 0;
    FcEulerMatrix expected=fc_euler_matrix(space==FC_ATTACHMENT_ROTATION,axes,
                                            sample(y),sample(x),sample(z));
    uint32_t words[11];
    for (unsigned i=0;i<11;i++) words[i]=0xdeadbeef;
    fc_rotate_axes(words+1,space,y+4096,x+8192,z+4096,axes?wave:NULL);
    for (unsigned i=0;i<9;i++) assert(words[i+1]==expected.v[i]);
    assert(words[0]==0xdeadbeef && words[10]==0xdeadbeef);
}

int main(void) {
    for (unsigned i=0;i<=1024;i++) wave[i]=(uint16_t)(32*i);
    check_wave();
    check_bearings();
    for (unsigned axes=0;axes<8;axes++) {
        check_basis(FC_WORLD_ROTATION,axes);
        check_basis(FC_ATTACHMENT_ROTATION,axes);
    }
    return 0;
}
