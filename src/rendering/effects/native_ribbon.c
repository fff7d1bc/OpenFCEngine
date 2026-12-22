#include "native_ribbon.h"
#include "rendering/models/native_modelsvc.h"
#include "math/native_vector.h"

/* The game passes unsigned bit patterns to a signed loop test.
   A single slot is terminated without linking another record. */
FcRibbonPool fc_ribbon_pool(uint32_t count,uint32_t stride) {
    uint32_t links=count-1;
    return (FcRibbonPool){count*stride,(int32_t)links>0?links:0};
}

/* A bound sprite follows its leaf at every width. Only a retry after
   a missing handle depends on width. Birth makes its own first attempt. */
enum FcRibbonSpriteAction fc_ribbon_sprite_action(uint32_t width,bool bound) {
    if (bound) return FC_RIBBON_UPDATE_SPRITE;
    return (int32_t)width>FC_RIBBON_RETRY_WIDTH?FC_RIBBON_RETRY_SPRITE:FC_RIBBON_WAIT;
}

uint32_t fc_ribbon_template_duration(uint8_t frames,int16_t interval) {
    return frames*(uint32_t)interval;
}

uint32_t fc_ribbon_axis(uint32_t direction,uint32_t speed) {
    return fc_shift_signed(fc_shift_signed(direction,4)*speed,12);
}

uint32_t fc_ribbon_width(int16_t extent,int16_t duration) {
    return duration?(uint32_t)((int32_t)extent*4096/duration):0;
}

uint16_t fc_ribbon_motion_flags(uint16_t flags,int16_t speed,int16_t jitter,int16_t acceleration) {
    if (speed || jitter || acceleration) flags|=FC_RIBBON_MOVING;
    return flags;
}

FcRibbonTravel fc_ribbon_travel(uint32_t duration,int16_t speed,int16_t spacing) {
    uint32_t distance=fc_shift_signed(duration*(uint32_t)speed,12);
    return (FcRibbonTravel){distance,(int32_t)distance>spacing};
}

/* Compare signed halfwords, then spend the entire spacing word before
   trying the pool. Even a failed allocation consumes this distance. */
FcRibbonSpacing fc_ribbon_spacing(uint32_t distance,uint32_t spacing) {
    bool take=(int16_t)distance>=(int16_t)spacing;
    return (FcRibbonSpacing){take?distance-spacing:distance,take};
}

FcRibbonCountdown fc_ribbon_countdown(int8_t life) {
    if (life<=0) return (FcRibbonCountdown){life,false,false};
    return (FcRibbonCountdown){life-1,true,life==1};
}

FcRibbonFrame fc_ribbon_frame(uint8_t frame,int8_t first,int8_t count) {
    int16_t end=first+count;
    int8_t advanced=(int8_t)(frame+1);
    return (FcRibbonFrame){end,advanced,advanced>=end};
}

enum FcRibbonTint fc_ribbon_tint_target(uint8_t stage) {
    if (stage>=FC_RIBBON_STAGES) return FC_RIBBON_FADED;
    return stage==FC_RIBBON_LAST_STAGE?FC_RIBBON_TO_BLACK:FC_RIBBON_TO_NEXT;
}

FcRibbonFade fc_ribbon_fade(unsigned from,unsigned to,int16_t duration) {
    if (duration<FC_RIBBON_MIN_FADE) return (FcRibbonFade){0};
    uint32_t scaled=(to-from)<<12;
    int32_t n=(int32_t)scaled;
    return (FcRibbonFade){scaled,(uint32_t)(n/duration),(uint32_t)(n%duration)};
}

FcRibbonColor fc_ribbon_color(uint8_t current,uint32_t increment,uint8_t target) {
    uint32_t sum=current+increment;
    int pending=(int32_t)increment>0?(int32_t)sum<target:
                (int32_t)increment<0 && (int32_t)sum>target;
    return (FcRibbonColor){sum,!increment?current:pending?(uint8_t)sum:target,(uint8_t)pending};
}

/* The PC compares the sum. A visited leaf still contributes its stage
   after removal, and the head starts with a fully faded neighbor. */
bool fc_ribbon_expired(uint8_t previous,uint8_t current) {
    return previous+current==2*FC_RIBBON_STAGES;
}

uint32_t fc_ribbon_tint_step(uint32_t rate,uint32_t ticks) {
    return fc_shift_signed(rate*ticks,8);
}

uint32_t fc_ribbon_accumulate(uint32_t rate,uint32_t elapsed) {
    return fc_shift_signed(rate*elapsed,12);
}

uint32_t fc_ribbon_position(uint32_t coordinate,uint32_t velocity,uint32_t elapsed) {
    return coordinate+fc_shift_signed(velocity*elapsed,8);
}

uint16_t fc_ribbon_damp(int16_t velocity,int16_t drag) {
    uint32_t speed=(uint32_t)velocity;
    return (uint16_t)(speed-fc_shift_signed(speed*(uint32_t)drag,12));
}

/* Rotate the chord a quarter turn and wrap both differences to signed
   halfwords before the strand length and scaling calculations. */
FcRibbonNormal fc_ribbon_normal(int16_t x0,int16_t y0,int16_t x1,int16_t y1) {
    return (FcRibbonNormal){(int16_t)(y1-y0),(int16_t)(x0-x1)};
}

/* Only keys zero and one name fixed textures. Larger keys fall back to
   zero. Negative keys defer selection to the leaf at each segment. */
enum FcRibbonMaterial fc_ribbon_material(uint16_t flags,int8_t key) {
    if (flags&FC_RIBBON_SPLIT) return FC_RIBBON_UNTEXTURED;
    if (key<0) return FC_RIBBON_ANIMATED;
    return key==1?FC_RIBBON_SECONDARY:FC_RIBBON_PRIMARY;
}

uint32_t fc_ribbon_depth(int16_t first,int16_t second) {
    return fc_asr32((uint32_t)first+second,1)-FC_MODEL_DEPTH_BIAS;
}

uint32_t fc_ribbon_uv(unsigned start,unsigned length) {
    return (start+length-1)&255;
}

/* Different samples may supply the two inside bits. Any additional
   bit rejects the joint or segment, including a near-plane failure. */
bool fc_ribbon_clip(unsigned combined) {
    return combined==FC_MODEL_INSIDE_BOTH;
}
