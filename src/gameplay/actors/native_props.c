#include "native_props.h"
#include "math/native_vector.h"

/* A grid square contains 4 by 4 subcells. An endpoint outside the
 * current square contributes all the way to its corresponding edge. */
static unsigned subcell(uint32_t center,uint32_t edge,unsigned fallback) {
    return ((center^edge)>>17)?fallback:(edge>>15)&3;
}

FcPropMask fc_props_mask(uint32_t z,uint32_t x,uint32_t z0,uint32_t z1,uint32_t x0,uint32_t x1) {
    unsigned first=subcell(z,z0,0),last=subcell(z,z1,3);
    unsigned top=subcell(x,x0,0),bottom=subcell(x,x1,3);
    uint32_t bits=0;
    for (unsigned row=top;row<=bottom;row++)
        for (unsigned col=first;col<=last;col++)
            bits|=0x8000u>>(row*4+col);
    return (FcPropMask){bits,bits&1?1:3};
}

uint32_t fc_props_cadence(uint32_t rate) {
    return rate==0?0:rate==1?255:FC_PROP_HZ/rate;
}

uint32_t fc_props_swing(uint32_t degrees) {
    return (degrees<<12)/360;
}

uint32_t fc_props_scale(uint32_t amount,uint32_t draw) {
    return amount>>31?amount+64+draw%(0u-2*amount):amount;
}

uint32_t fc_props_cell_index(uint32_t x,uint32_t z,uint32_t columns) {
    return fc_shift_signed(x,17)*columns+fc_shift_signed(z,17);
}

unsigned fc_props_slot(uint32_t available) {
    unsigned n=0;
    while (available && !(available&1)) { ++n; available>>=1; }
    return n;
}

/* Reflect without repeating the two endpoints. The reflected clock
 * is signed, while the ordinary loop uses the unsigned clock. */
FcPropFrame fc_props_frame(uint32_t now,uint32_t count,uint32_t rate,int reflect) {
    if (!rate) return (FcPropFrame){0,0,0};
    uint32_t period=count*rate;
    if (!reflect) {
        uint32_t frame=period?(now%period)/rate:0;
        return (FcPropFrame){period,frame,frame};
    }
    period=2*(count-1)*rate;
    int64_t tick=(int32_t)now;
    int64_t remainder=period?tick%(int32_t)period:0;
    uint32_t frame=(uint32_t)(remainder/rate);
    if ((int32_t)frame<(int32_t)count) return (FcPropFrame){period,frame,frame};
    return (FcPropFrame){period,2*count-frame-2,2*count};
}

uint32_t fc_props_phase(uint32_t now,uint32_t speed) {
    if (speed>>31) return 4095-((now*(0u-speed))&4095);
    return (now*speed)&4095;
}

uint32_t fc_props_offset(uint32_t phase,uint32_t amplitude) {
    uint32_t scaled=(uint32_t)((int32_t)(phase*amplitude*2)/4096);
    int reverse=(int32_t)scaled<=(int32_t)amplitude;
    if (!reverse) scaled-=amplitude;
    if ((int32_t)scaled>(int32_t)fc_shift_signed(amplitude,1)) scaled=amplitude-scaled;
    return reverse?0u-scaled:scaled;
}
