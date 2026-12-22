/* Polygon topology and fixed-point scaling in the PC effect mesh. */
#include "native_shape.h"
#include "math/native_vector.h"

FcDomeFace fc_dome_face(uint32_t upper,uint32_t lower,int apex) {
    if (apex) return (FcDomeFace){3,{0,lower,lower+1}};
    return (FcDomeFace){4,{upper,lower,lower+1,upper+1}};
}

uint32_t fc_dome_component(uint32_t coordinate,uint32_t scale) {
    return fc_shift_signed(coordinate*scale,12);
}

int fc_ring_divisions(int requested) {
    return requested/8*8;
}

FcRingFade fc_ring_fade(uint32_t duration,uint32_t peak) {
    /* The two shifts round separately. Use the same initial value on
     * malformed zero-duration data as the current PC compatibility layer. */
    const uint32_t scale=0x80000000u;
    uint32_t denominator=fc_shift_signed(duration*4800u,1);
    uint32_t step=denominator?scale/denominator:scale;
    uint32_t product=(step>>4)*peak;
    return (FcRingFade){product>>4,denominator?scale%denominator:0,(product>>3)&1};
}

uint32_t fc_ring_outer(uint32_t distance,uint32_t width,uint32_t flags) {
    return (distance+width*((flags&16)?2u:1u))<<4;
}

FcRingClock fc_ring_clock(int16_t remaining) {
    unsigned overdue=(unsigned)-(int)remaining;
    return (FcRingClock){20-overdue%20,1+overdue/20};
}

/* The animation cursor is signed and wraps towards zero. */
FcRingTile fc_ring_tile(int16_t index,int16_t cycle,int16_t columns) {
    int tile=cycle?index%cycle:-(index<0);
    int row=columns?tile/columns:tile;
    int column=columns?tile%columns:-(tile<0);
    return (FcRingTile){(uint32_t)tile,(uint32_t)row,(uint32_t)column};
}

uint32_t fc_ring_delta(uint32_t rate,uint32_t elapsed) {
    return fc_shift_signed(rate*elapsed,8);
}

uint32_t fc_ring_rotate(uint32_t old,uint32_t rate,uint32_t elapsed) {
    int angle=(int16_t)old+(int16_t)fc_ring_delta(rate,elapsed);
    return (uint32_t)(angle%4096);
}

unsigned fc_dome_patches(uint16_t radius,unsigned mode,FcDomePatch out[16]) {
    unsigned used=0;
    for (unsigned y=0;y<2;++y) {
        if (y && (mode&FC_DOME_POSITIVE_Y)) continue;
        for (unsigned z=0;z<2;++z) {
            if (z && (mode&FC_DOME_FORWARD)) continue;
            for (unsigned i=0;i<4;++i) {
                unsigned x=z?(i&1):(i>>1);
                unsigned swap=z?(i>>1):(i&1);
                out[used++]=(FcDomePatch){{x?-radius:radius,y?-radius:radius,z?-radius:radius},
                                          swap?2:0,swap?0:2};
            }
        }
    }
    return used;
}

uint32_t fc_dome_gradient(unsigned start,unsigned end,int steps) {
    int delta=((int)end-(int)start)*16;
    return (uint32_t)(steps?delta/steps:delta);
}

uint32_t fc_dome_depth(uint32_t first,uint32_t other) {
    return (int16_t)first<(int16_t)other?first:other;
}

FcRingLayout fc_ring_layout(int divisions,uint32_t flags) {
    int step=divisions?512/divisions:512;
    uint32_t sectors=(uint32_t)divisions;
    if (flags&0x200) sectors=fc_shift_signed(sectors,1);
    return (FcRingLayout){(uint32_t)step,sectors,(flags&0x400)?2u:8u,(uint32_t)divisions-1};
}

uint32_t fc_ring_nearest(const uint32_t *depths,unsigned count) {
    uint32_t nearest=depths[1];
    for (unsigned i=0;i<count;++i)
        if ((int16_t)depths[i]<(int16_t)nearest) nearest=depths[i];
    return nearest;
}

uint32_t fc_ring_average(int16_t a,int16_t b,int16_t c,int16_t d) {
    return fc_shift_signed((uint32_t)(a+b+c+d),2)-256;
}

uint32_t fc_ring_side(uint32_t channel,uint32_t extent) {
    return (channel+extent-1)&255;
}
