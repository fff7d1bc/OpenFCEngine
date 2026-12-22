#ifndef FC_NATIVE_SPRITE_DRAW_H
#define FC_NATIVE_SPRITE_DRAW_H
#include "math/native_integer.h"
#include "native_sprites.h"

/* The low byte travels from the owner into the live sprite. The
   shared fade bit stays with the owner. */
enum {
    FC_SPRITE_TWO_SIDED=1, FC_SPRITE_BLEND=2,
    FC_SPRITE_BLEND_2=0x10, FC_SPRITE_BLEND_3=0x20,
    FC_SPRITE_TINT=FC_SPRITE_BLEND_2|FC_SPRITE_BLEND_3,
    FC_SPRITE_SHARED_FADE=0x100,
    FC_SPRITE_LAST_ADMITTED_COUNT=350, FC_SPRITE_MIN_RADIUS=40,
    FC_SPRITE_MIN_FADE=16, FC_SPRITE_COLLECT_INTERVAL=1200
};

/* Fixed point products narrow to 32 bits before the signed shift. */
static inline uint32_t fc_sprite_scale(uint32_t value,uint32_t scale,unsigned shift) {
    return fc_asr32(value*scale,shift&31);
}

int16_t fc_sprite_interval(int16_t rate);
uint32_t fc_sprite_random_angle(uint32_t draw,int16_t amplitude);
uint32_t fc_sprite_diameter(int16_t radius);

typedef struct { uint32_t rate,remainder; } FcSpriteRate;
typedef struct { uint32_t sum,value; } FcSpriteColor;
enum FcSpriteFade { FC_SPRITE_NO_FADE, FC_SPRITE_DRAIN, FC_SPRITE_INTERPOLATE };
enum FcSpriteFade fc_sprite_fade(uint16_t flags,int16_t duration);
FcSpriteRate fc_sprite_color_rate(uint32_t change,int16_t duration);
FcSpriteColor fc_sprite_color_step(uint8_t value,uint8_t goal,uint32_t delta);

/* Drawing skips expired nodes but still visits the rest of the cell.
   A permanent sprite skips the clock. Protection only affects collection. */
static inline int fc_sprite_live(int32_t expiry,FcSpriteClock clock) {
    return fc_sprite_permanent(expiry) || !fc_sprite_expired(expiry,(int32_t)clock());
}

typedef struct { uint32_t x,y,z; } FcSpriteOrigin;
FcSpriteOrigin fc_sprite_origin(uint32_t row,uint32_t column,uint32_t x,uint32_t y,uint32_t z);
uint8_t fc_sprite_clip_union(uint32_t codes);
int32_t fc_sprite_frame_index(uint32_t elapsed,int16_t interval,uint8_t count);

typedef struct { uint32_t along_x,along_y,across_x,across_y; } FcSpriteAxes;
uint32_t fc_sprite_frame_radius(int16_t projected_width,uint8_t size,uint8_t shift);
FcSpriteAxes fc_sprite_axes(uint32_t width,uint32_t height,uint32_t sine,uint32_t cosine);

uint32_t fc_sprite_packet_kind(uint32_t flags);
uint32_t fc_sprite_blend(uint32_t flags);
typedef struct { int sheet; uint8_t slot; } FcSpriteTexture;
FcSpriteTexture fc_sprite_texture(uint32_t bank);

#endif
