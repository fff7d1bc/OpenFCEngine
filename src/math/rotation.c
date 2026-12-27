#include "native_euler.h"
#include "native_integer.h"

static FcSinCos sample_pair(uint32_t phase,const volatile uint16_t *quarter) {
    unsigned index=phase&1023;
    uint32_t s=2u*quarter[index];
    uint32_t c=2u*quarter[1024-index];
    return fc_orient_wave(s,c,(phase>>10)&3);
}

void fc_sincos(uint32_t phase,const volatile uint16_t *quarter,
               volatile uint32_t *sine,volatile uint32_t *cosine) {
    FcSinCos pair=sample_pair(phase,quarter);
    *sine=pair.sine;
    *cosine=pair.cosine;
}

uint32_t fc_sine_value(uint32_t phase,const volatile uint16_t *quarter) {
    unsigned index=phase&1023;
    uint32_t magnitude=2u*quarter[phase&1024 ? 1024-index : index];
    return phase&2048 ? 0u-magnitude : magnitude;
}

uint32_t fc_coarse_heading(uint32_t x,uint32_t y) {
    if (!(x|y)) return 0;
    uint32_t a=fc_angle_magnitude(x),b=fc_angle_magnitude(y);
    int swap=fc_steeper(a,b);
    unsigned sector=(x>>31)|((y>>31)<<1)|((unsigned)swap<<2);
    uint32_t q=fc_short_ratio(swap?a:b,swap?b:a).quotient;
    switch (sector) {
    case 0:return q;
    case 1:return 128-q;
    case 2:return 0u-q;
    case 3:return q-128;
    case 4:return 64-q;
    case 5:return q+64;
    case 6:return q-64;
    default:return 0u-64-q;
    }
}

uint32_t fc_heading(uint32_t x,uint32_t y,const volatile uint32_t *knots) {
    if (!(x|y)) return 0;
    FcBearingRatio r=fc_bearing_ratio(x,y);
    uint32_t ratio=fc_fixed_product(r.numerator,r.reciprocal);
    if (r.inverted) ratio=0u-ratio;
    int32_t index=(int32_t)fc_asr32(ratio,12);
    uint32_t next=knots[index+1];
    uint32_t first=knots[index];
    uint32_t slope=16*(next-first)+8;
    uint32_t delta=fc_fixed_product(slope,ratio&4095);
    uint32_t offset=fc_asr32(delta+knots[index],8);
    return fc_bearing_sector(r.sector,offset);
}

void fc_rotate_axes(volatile uint32_t basis[9],FcRotationSpace space,
                    uint32_t yaw,uint32_t pitch,uint32_t roll,
                    const volatile uint16_t *quarter) {
    yaw&=4095;
    pitch&=4095;
    roll&=4095;
    unsigned axes=(yaw ? FC_EULER_Y : 0) |
                  (pitch ? FC_EULER_X : 0) |
                  (roll ? FC_EULER_Z : 0);
    FcSinCos y={0,65536},x=y,z=y;
    if (axes<=FC_EULER_Y) {
        basis[4]=65536;
        basis[7]=0;
        basis[5]=0;
        basis[3]=0;
        basis[1]=0;
    }
    if (roll) z=sample_pair(roll,quarter);
    if (pitch) x=sample_pair(pitch,quarter);
    if (yaw) y=sample_pair(yaw,quarter);
    FcEulerMatrix matrix=fc_euler_matrix(space==FC_ATTACHMENT_ROTATION,axes,y,x,z);

    /* Each digit names a column-major element in publication order.
       The identity and yaw branches already wrote five elements above. */
    static const char *const order[][8]={
        {"8062","8062","840563217","107245368","048176523","467182035","637082145","701245836"},
        {"8062","8062","840563217","107245368","048176523","352480167","128053467","201345867"}
    };
    for (const char *entry=order[space][axes];*entry;entry++) {
        unsigned i=(unsigned)(*entry-'0');
        basis[i]=matrix.v[i];
    }
}
