#include "native_sprite_draw.h"

/* Zero rate selects the signed interval -1. A nonzero rate can
   produce zero by truncation, including a rate less than -300. */
int16_t fc_sprite_interval(int16_t rate) {
    return rate?300/rate:-1;
}

uint32_t fc_sprite_random_angle(uint32_t draw,int16_t amplitude) {
    return fc_sprite_scale(draw&FC_SPRITE_ANGLE_MASK,0u-(uint32_t)amplitude,12);
}

uint32_t fc_sprite_diameter(int16_t radius) {
    return 2u*(radius<FC_SPRITE_MIN_RADIUS?FC_SPRITE_MIN_RADIUS:radius);
}

/* Setup suppresses slopes for short fades. An update still calls the
   selected child for every positive duration, even with zero deltas. */
enum FcSpriteFade fc_sprite_fade(uint16_t flags,int16_t duration) {
    if (duration<=0 || !(flags&FC_SPRITE_TINT)) return FC_SPRITE_NO_FADE;
    return flags&FC_SPRITE_SHARED_FADE?FC_SPRITE_DRAIN:FC_SPRITE_INTERPOLATE;
}

FcSpriteRate fc_sprite_color_rate(uint32_t change,int16_t duration) {
    if (duration<FC_SPRITE_MIN_FADE) return (FcSpriteRate){0,0};
    int32_t scaled=(int32_t)(change<<12);
    return (FcSpriteRate){(uint32_t)(scaled/duration),(uint32_t)(scaled%duration)};
}

FcSpriteColor fc_sprite_color_step(uint8_t value,uint8_t goal,uint32_t delta) {
    uint32_t sum=value+delta;
    int reached=(int32_t)delta>0?(int32_t)sum>=goal:
                (int32_t)delta<0 && (int32_t)sum<=goal;
    return (FcSpriteColor){sum,reached?goal:sum};
}

/* The row locates X, the column locates Z. Subtract the camera before
   converting to the smaller units used by the packed sprite positions. */
FcSpriteOrigin fc_sprite_origin(uint32_t row,uint32_t column,uint32_t x,uint32_t y,uint32_t z) {
    return (FcSpriteOrigin){
        fc_asr32((row<<FC_SPRITE_CELL_SHIFT)-x,4),
        fc_asr32(0u-y,4),
        fc_asr32((column<<FC_SPRITE_CELL_SHIFT)-z,4)
    };
}

uint8_t fc_sprite_clip_union(uint32_t codes) {
    return (uint8_t)(codes|(codes>>8)|(codes>>16)|(codes>>24));
}

int32_t fc_sprite_frame_index(uint32_t elapsed,int16_t interval,uint8_t count) {
    /* Interval -1 is valid. Retain the signed remainder and truncate the
       age quotient before the second division, including at clock wrap. */
    if (!interval || !count) return 0;
    int64_t age=(int32_t)elapsed;
    int32_t frame=(int32_t)(age/interval);
    return frame%count;
}

/* Rotated animation frames take both extents from the projected width.
   The additional halving comes after the masked atlas shift. */
uint32_t fc_sprite_frame_radius(int16_t projected_width,uint8_t size,uint8_t shift) {
    return fc_asr32(fc_sprite_scale(size,(uint32_t)projected_width,shift),1);
}

FcSpriteAxes fc_sprite_axes(uint32_t width,uint32_t height,uint32_t sine,uint32_t cosine) {
    return (FcSpriteAxes){
        fc_sprite_scale(width,cosine,12),fc_sprite_scale(width,sine,12),
        fc_sprite_scale(height,sine,12),fc_sprite_scale(height,cosine,12)
    };
}

uint32_t fc_sprite_packet_kind(uint32_t flags) {
    uint32_t blend=flags&(FC_SPRITE_BLEND|FC_SPRITE_TINT)?8:0;
    return 0x84u | blend | (flags&FC_SPRITE_TINT?0x30:0);
}

uint32_t fc_sprite_blend(uint32_t flags) {
    return flags&FC_SPRITE_BLEND_2?2:flags&FC_SPRITE_BLEND_3?3:1;
}

FcSpriteTexture fc_sprite_texture(uint32_t bank) {
    /* Registered animation pages start at bank 128, following the eleven
       sheet slots. A continuation supplies the entire signed bank. */
    enum { sheets=11, first_page=128 };
    if ((int32_t)bank<sheets) return (FcSpriteTexture){1,(uint8_t)bank};
    return (FcSpriteTexture){0,(uint8_t)(bank-first_page+sheets)};
}
