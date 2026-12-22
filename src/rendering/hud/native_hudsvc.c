#include "native_hudsvc.h"
#include "math/native_integer.h"

/* Palette zero is transparent. The remaining 15 shades run from
   two sixteenths through full intensity, with a low-light flag. */
void fc_hud_palette(uint16_t output[FC_HUD_PALETTE_SIZE],unsigned red,unsigned green,unsigned blue,int rgb565) {
    unsigned r=red&255,g=green&255,b=blue&255;
    unsigned low=rgb565?0x20:0x8000;
    output[0]=0;
    for (unsigned scale=2;scale<=16;scale++) {
        unsigned rgb=((r*scale>>4)<<(rgb565?11:10)) |
                     ((g*scale>>4)<<(rgb565?6:5)) | (b*scale>>4);
        output[scale-1]=(uint16_t)(rgb | (scale<8?low:0));
    }
}

static inline uint32_t high_product(uint32_t a,uint32_t b) {
    return (uint32_t)(((int64_t)(int32_t)a*(int32_t)b)>>32);
}

static inline uint32_t toward_zero(uint32_t v) {
    return v+(v>>31);
}

uint32_t fc_hud_origin(uint32_t v,unsigned mode,int vertical) {
    uint32_t half=fc_asr32(v,1),bias=0;
    switch (mode) {
    case 1:return fc_asr32(2*v+half,1);
    case 2:return v+half;
    case 3:return (uint32_t)((int32_t)(8*v)/5);
    case 4:return 2*v;
    case 5:v=2*v+half;bias=4;break;
    case 6:v*=3;bias=6;break;
    case 7:v=(uint32_t)((int32_t)(16*v)/5);bias=6;break;
    case 8:v=4*v-half;bias=7;break;
    case 9:v*=4;bias=8;break;
    case 10:v=4*v+(v&~1u);bias=10;break;
    }
    return v+(vertical?bias:0);
}

uint32_t fc_hud_width(uint32_t n,unsigned mode) {
    switch (mode) {
    case 0:return 2*n;
    case 1:return toward_zero(fc_asr32(high_product(16*n,0x66666667),2));
    case 2:return n+toward_zero(high_product(n,0x55555556));
    case 3:return n+(uint32_t)((int32_t)n/4);
    case 5:return n+toward_zero(fc_asr32(high_product(n,0x99999999),1));
    case 6:return n+toward_zero(fc_asr32(high_product(n,0x55555555)-n,1));
    case 7:return (uint32_t)((int32_t)(5*n)/8);
    case 8:return toward_zero(fc_asr32(high_product(4*n,0x92492493)+4*n,2));
    case 9:return fc_asr32(n,1);
    case 10:return toward_zero(fc_asr32(high_product(n*2,0x66666667),1));
    default:return n;
    }
}

/* Calculate the darker edge before dimming either side. The two
   truncations are toward zero, even for signed channel values. */
FcHudChannel fc_hud_channel(uint32_t intensity,int dimmed) {
    int32_t bright=(int32_t)intensity;
    int32_t shade=bright/4;
    if (dimmed) { bright/=2; shade/=2; }
    return (FcHudChannel){(uint32_t)bright,(uint32_t)shade};
}

int fc_hud_show_bearing(uint32_t dz,uint32_t dx) {
    return (int32_t)fc_magnitude32(dz)>8192 || (int32_t)fc_magnitude32(dx)>8192;
}

uint32_t fc_hud_radar_center(unsigned player,int split) {
    return player==1 && split?0x820000:0x1e0000;
}

int fc_hud_mark_visible(unsigned color,unsigned blink) {
    return (color&31)<23 || blink;
}

uint32_t fc_hud_plot_axis(uint32_t value) {
    return fc_asr32(value+fc_asr32(value,1),12);
}

/* Subtract in the wrapping world coordinates before reducing precision.
   The projection returns signed quarter-pixels for sprite placement. */
uint32_t fc_hud_sight_axis(uint32_t world,uint32_t eye) {
    return fc_asr32(world-eye,4);
}

uint32_t fc_hud_target_corner(int16_t projected) {
    return fc_asr32((uint32_t)projected,2)-FC_HUD_TARGET_SIZE;
}

/* The sight line ends at the obstruction, even when the sprite marks
   a target beyond it. Clamp the sort key but keep the signed difference. */
FcSightDepth fc_hud_sight_depth(int16_t muzzle,int16_t impact) {
    int nearer=muzzle<impact?muzzle:impact;
    return (FcSightDepth){nearer<FC_HUD_SIGHT_NEAR?FC_HUD_SIGHT_NEAR:nearer,
                          nearer-FC_HUD_SIGHT_NEAR};
}
