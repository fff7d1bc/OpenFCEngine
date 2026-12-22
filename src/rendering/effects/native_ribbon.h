#ifndef FC_NATIVE_RIBBON_H
#define FC_NATIVE_RIBBON_H
#include <stdbool.h>
#include <stdint.h>
#include "native_effect_bank.h"
#include "math/native_integer.h"
#include "rendering/view/native_projection.h"

/* A stop and a final timer notification both close the trail to new
   leaves. Only an explicit stop can immediately remove a swept trail. */
enum {
    FC_RIBBON_RETIRE_EMPTY=1, FC_RIBBON_SPRITES=2, FC_RIBBON_SPLIT=4,
    FC_RIBBON_CHECK_FLOOR=8,
    FC_RIBBON_FIXED_OFFSET=16, FC_RIBBON_NO_EMISSION=0x2000,
    FC_RIBBON_SWEPT=0x4000, FC_RIBBON_MOVING=0x8000,
    FC_RIBBON_DRAIN=FC_RIBBON_RETIRE_EMPTY|FC_RIBBON_NO_EMISSION
};
enum FcRibbonAction {
    FC_RIBBON_START, FC_RIBBON_IGNORE, FC_RIBBON_ACCEPT, FC_RIBBON_STOP,
    FC_RIBBON_MARK, FC_RIBBON_RELEASE, FC_RIBBON_RELAY
};

/* The common handler gets the first chance at every method. */
static inline enum FcRibbonAction fc_ribbon_action(uint32_t method) {
    switch (method) {
    case FC_FX_METHOD_START:   return FC_RIBBON_START;
    case 1: case 9:            return FC_RIBBON_IGNORE;
    case 6:                    return FC_RIBBON_ACCEPT;
    case FC_FX_METHOD_STOP:    return FC_RIBBON_STOP;
    case FC_FX_METHOD_FINAL:   return FC_RIBBON_MARK;
    case FC_FX_METHOD_RELEASE: return FC_RIBBON_RELEASE;
    default:                   return FC_RIBBON_RELAY;
    }
}

typedef struct { bool acknowledge,remove; } FcRibbonStop;
static inline FcRibbonStop fc_ribbon_stop(enum FcRibbonAction action,uint16_t flags) {
    bool requested=action==FC_RIBBON_STOP;
    return (FcRibbonStop){requested,requested && (flags&FC_RIBBON_SWEPT)};
}

/* Each axis uses a new draw and a freshly sampled signed amplitude. */
static inline uint32_t fc_ribbon_jitter(uint32_t draw,int16_t amplitude) {
    return fc_asr32(fc_asr32(draw,20)*(uint32_t)amplitude,12);
}

enum {
    FC_RIBBON_FIRST_FRAME=1, FC_RIBBON_FRAME_COUNT=4, FC_RIBBON_INTERVAL=75,
    FC_RIBBON_RETRY_WIDTH=0x500
};
enum FcRibbonSpriteAction { FC_RIBBON_UPDATE_SPRITE, FC_RIBBON_RETRY_SPRITE, FC_RIBBON_WAIT };
enum FcRibbonSpriteAction fc_ribbon_sprite_action(uint32_t width,bool bound);
uint32_t fc_ribbon_template_duration(uint8_t frames,int16_t interval);

typedef struct { uint32_t bytes,links; } FcRibbonPool;
FcRibbonPool fc_ribbon_pool(uint32_t count,uint32_t stride);

/* Owner setup and the distance budget for new leaves. */
typedef struct { uint32_t distance; bool swept; } FcRibbonTravel;
typedef struct { uint32_t remaining; bool take; } FcRibbonSpacing;
uint32_t fc_ribbon_axis(uint32_t direction,uint32_t speed);
uint32_t fc_ribbon_width(int16_t extent,int16_t duration);
uint16_t fc_ribbon_motion_flags(uint16_t flags,int16_t speed,int16_t jitter,int16_t acceleration);
FcRibbonTravel fc_ribbon_travel(uint32_t duration,int16_t speed,int16_t spacing);
FcRibbonSpacing fc_ribbon_spacing(uint32_t distance,uint32_t spacing);

/* The leaf's visit count and its animation clock run independently. */
enum { FC_LEAF_MARKED=1 };
typedef struct { int8_t remaining; bool decrement,mark; } FcRibbonCountdown;
typedef struct { int16_t end; int8_t advanced; bool wrap; } FcRibbonFrame;
FcRibbonCountdown fc_ribbon_countdown(int8_t life);
FcRibbonFrame fc_ribbon_frame(uint8_t frame,int8_t first,int8_t count);

enum { FC_RIBBON_MIN_FADE=16, FC_RIBBON_STAGES=3, FC_RIBBON_LAST_STAGE=FC_RIBBON_STAGES-1 };
enum FcRibbonTint { FC_RIBBON_TO_NEXT, FC_RIBBON_TO_BLACK, FC_RIBBON_FADED };
typedef struct { uint32_t scaled,rate,remainder; } FcRibbonFade;
typedef struct { uint32_t sum; uint8_t value,pending; } FcRibbonColor;
enum FcRibbonTint fc_ribbon_tint_target(uint8_t stage);
FcRibbonFade fc_ribbon_fade(unsigned from,unsigned to,int16_t duration);
FcRibbonColor fc_ribbon_color(uint8_t current,uint32_t increment,uint8_t target);
bool fc_ribbon_expired(uint8_t previous,uint8_t current);

/* Tint uses raw ticks. Width and motion use ticks multiplied by sixteen. */
uint32_t fc_ribbon_tint_step(uint32_t rate,uint32_t ticks);
uint32_t fc_ribbon_accumulate(uint32_t rate,uint32_t elapsed);
uint32_t fc_ribbon_position(uint32_t coordinate,uint32_t velocity,uint32_t elapsed);
uint16_t fc_ribbon_damp(int16_t velocity,int16_t drag);

/* Camera-relative points lose four fractional bits before projection.
   The local path uses zero as the origin. */
static inline uint32_t fc_ribbon_packed(uint32_t value,uint32_t origin) {
    return fc_asr32(value-origin,4);
}
typedef struct { int16_t x,y; } FcRibbonNormal;
FcRibbonNormal fc_ribbon_normal(int16_t x0,int16_t y0,int16_t x1,int16_t y1);

enum FcRibbonMaterial {
    FC_RIBBON_UNTEXTURED=-2, FC_RIBBON_ANIMATED=-1,
    FC_RIBBON_PRIMARY=0, FC_RIBBON_SECONDARY=1
};
enum FcRibbonMaterial fc_ribbon_material(uint16_t flags,int8_t key);

/* A full face uses both edges. Each untextured half joins one edge
   to the center line. Corners wind around the two endpoints. */
enum FcRibbonFace { FC_RIBBON_FULL, FC_RIBBON_POSITIVE, FC_RIBBON_NEGATIVE };
static inline int fc_ribbon_side(enum FcRibbonFace face,unsigned corner) {
    if (corner==0 || corner==3) return face==FC_RIBBON_NEGATIVE?0:1;
    return face==FC_RIBBON_POSITIVE?0:-1;
}

/* Negative coordinates pass. A failed X test skips the Y read. */
static inline bool fc_ribbon_visible_x(int16_t x) { return x<FC_PROJECT_WIDTH; }
static inline bool fc_ribbon_visible_y(int16_t y) { return y<FC_PROJECT_HEIGHT; }

/* Keep the full biased midpoint in scratch. Accepted faces publish
   only its signed low half, which can wrap across the depth boundary. */
uint32_t fc_ribbon_depth(int16_t first,int16_t second);
static inline uint32_t fc_ribbon_packet_depth(uint32_t depth) {
    return (uint32_t)(int16_t)depth;
}
uint32_t fc_ribbon_uv(unsigned start,unsigned length);
bool fc_ribbon_clip(unsigned combined);
#endif
