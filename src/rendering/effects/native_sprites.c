#include "native_sprites.h"
#include "math/native_integer.h"

/* PC palette brightness is in units of 1/32. The extra green bit
   in 565 takes the source flag from the high bit of the 1555 input. */
static unsigned tint_lane(unsigned lane,unsigned level) {
    unsigned v=((lane&31)*level+16)>>5;
    return v>31?31:v;
}

uint16_t fc_sprite_tint(uint16_t pixel,unsigned level,int rgb565) {
    unsigned rg=tint_lane(pixel>>10,level)*32+tint_lane(pixel>>5,level);
    unsigned b=tint_lane(pixel,level);
    unsigned flag=pixel&0x8000;
    return (uint16_t)(rgb565?((rg<<6)|(flag>>10)|b):((rg<<5)|flag|b));
}

FcSpriteFloor fc_sprite_floor(int8_t selector) {
    switch (selector) {
    case -3:return (FcSpriteFloor){0,0};
    case 0:return (FcSpriteFloor){1,-1};
    case 1:return (FcSpriteFloor){1,-2};
    default:return (FcSpriteFloor){1,selector-2};
    }
}

uint32_t fc_sprite_cell(uint32_t x,uint32_t z,uint32_t stride) {
    return fc_asr32(x,FC_SPRITE_CELL_SHIFT)*stride+fc_asr32(z,FC_SPRITE_CELL_SHIFT);
}

/* Only the stored index is narrow. Compare before truncating a new one. */
enum FcSpriteMove fc_sprite_move(int16_t previous,uint32_t cell) {
    if ((uint32_t)previous==cell) return FC_SPRITE_STAY;
    return previous<0?FC_SPRITE_ATTACH:FC_SPRITE_RELINK;
}

FcSpriteBound fc_sprite_bound(uint32_t width,uint32_t height) {
    /* Select on the sign of the wrapped difference. A signed maximum
       would choose the other side when the subtraction overflows. */
    uint32_t delta=height-width;
    return (FcSpriteBound){(int32_t)delta<0?width:height,delta};
}

FcSpriteXZ fc_sprite_halves(uint32_t width,uint32_t height) {
    return (FcSpriteXZ){(uint32_t)((int32_t)height/2),(uint32_t)((int32_t)width/2)};
}

void fc_sprite_quad(uint32_t width,uint32_t height,FcSpriteXZ points[FC_SPRITE_POINT_COUNT]) {
    FcSpriteXZ half=fc_sprite_halves(width,height);
    uint32_t x=fc_asr32(half.x,4),z=fc_asr32(half.z,4);
    points[0]=(FcSpriteXZ){0,0};
    points[1]=(FcSpriteXZ){0u-x,z};
    points[2]=(FcSpriteXZ){x,z};
    points[3]=(FcSpriteXZ){x,0u-z};
    points[4]=(FcSpriteXZ){0u-x,0u-z};
}

FcSpriteBillboard fc_sprite_billboard(uint32_t x,uint32_t z,uint32_t width,uint32_t height) {
    return (FcSpriteBillboard){
        (x&FC_SPRITE_CELL_MASK)>>4,(z&FC_SPRITE_CELL_MASK)>>4,
        fc_asr32(width,4),fc_asr32(height,4)
    };
}
