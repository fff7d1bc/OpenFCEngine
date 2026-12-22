#ifndef FC_NATIVE_SPRITES_H
#define FC_NATIVE_SPRITES_H
#include <stdint.h>

uint16_t fc_sprite_tint(uint16_t pixel,unsigned level,int rgb565);

enum {
    FC_SPRITE_BILLBOARD=0x04, FC_SPRITE_ROTATED=0x08, FC_SPRITE_PROTECTED=0x40,
    FC_SPRITE_MIN_SIZE=64, FC_SPRITE_ANGLE_MASK=4095, FC_SPRITE_POINT_COUNT=5,
    FC_SPRITE_CELL_SHIFT=17, FC_SPRITE_CELL_MASK=(1u<<FC_SPRITE_CELL_SHIFT)-1
};

static inline int fc_sprite_animated(int32_t key) {
    return key<0;
}

/* Protection stops collection in a cell. It has no bearing on the
   deadline used for drawing. Permanent entries skip the clock read. */
static inline int fc_sprite_permanent(int32_t expiry) {
    return expiry<0;
}
static inline int fc_sprite_expired(int32_t expiry,int32_t now) {
    return !fc_sprite_permanent(expiry) && now>=expiry;
}

typedef uint32_t (*FcSpriteClock)(void);
static inline uint32_t fc_sprite_deadline(int32_t lifetime,FcSpriteClock clock) {
    if (lifetime<0) return (uint32_t)lifetime;
    return (uint32_t)lifetime+clock();
}

/* Preserve the two short circuits. A permanent entry skips its flags.
   A protected temporary entry skips the clock and hides the rest of the
   list from this collection pass, even after its own deadline. */
enum FcSpriteVisit { FC_SPRITE_STOP_CELL, FC_SPRITE_KEEP, FC_SPRITE_RELEASE };
static inline enum FcSpriteVisit fc_sprite_visit(uint32_t node,int32_t expiry,
                                                 uint8_t (*flags)(uint32_t),FcSpriteClock clock) {
    if (fc_sprite_permanent(expiry) || (flags(node)&FC_SPRITE_PROTECTED))
        return FC_SPRITE_STOP_CELL;
    return fc_sprite_expired(expiry,(int32_t)clock())?FC_SPRITE_RELEASE:FC_SPRITE_KEEP;
}

/* Searching for zero returns the tail. For an absent nonzero handle
   the last predecessor distinguishes a stale link from an empty cell. */
typedef struct { uint32_t previous,current; } FcSpriteCursor;
static inline FcSpriteCursor fc_sprite_find(uint32_t head,uint32_t wanted,
                                            uint32_t (*next)(uint32_t)) {
    FcSpriteCursor cursor={0,head};
    while (cursor.current && cursor.current!=wanted) {
        cursor.previous=cursor.current;
        cursor.current=next(cursor.current);
    }
    return cursor;
}

typedef struct { int query; int32_t layer; } FcSpriteFloor;
FcSpriteFloor fc_sprite_floor(int8_t selector);

uint32_t fc_sprite_cell(uint32_t x,uint32_t z,uint32_t stride);
enum FcSpriteMove { FC_SPRITE_STAY, FC_SPRITE_ATTACH, FC_SPRITE_RELINK };
enum FcSpriteMove fc_sprite_move(int16_t previous,uint32_t cell);

/* The width spans Z and the height spans X. The visibility test takes
   signed half sizes in world units. The oriented points round again. */
typedef struct { uint32_t x,z; } FcSpriteXZ;
typedef struct { uint32_t bound,delta; } FcSpriteBound;
typedef struct { uint32_t x,z,width,height; } FcSpriteBillboard;
FcSpriteBound fc_sprite_bound(uint32_t width,uint32_t height);
FcSpriteXZ fc_sprite_halves(uint32_t width,uint32_t height);
void fc_sprite_quad(uint32_t width,uint32_t height,FcSpriteXZ points[FC_SPRITE_POINT_COUNT]);
FcSpriteBillboard fc_sprite_billboard(uint32_t x,uint32_t z,uint32_t width,uint32_t height);

#endif
