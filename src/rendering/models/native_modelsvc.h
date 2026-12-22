#ifndef FC_NATIVE_MODELSVC_H
#define FC_NATIVE_MODELSVC_H
#include <stdint.h>
#include "math/native_integer.h"
#include "gameplay/physics/native_segment.h"

uint32_t fc_model_lit_rgb(uint32_t color,uint32_t intensity);

/* Material bits 4..6 describe the source of the colour. A fragment
   has one normal even when the intact surface lights each vertex. */
typedef enum {
    FC_MODEL_FLAT_MONO, FC_MODEL_FLAT_RGB, FC_MODEL_FACE_MONO, FC_MODEL_FACE_RGB,
    FC_MODEL_VERTEX_MONO, FC_MODEL_VERTEX_RGB, FC_MODEL_SPECIAL_RGB, FC_MODEL_KEEP_COLOUR
} FcModelShade;
enum { FC_MODEL_TEXTURED=0x80, FC_MODEL_RGB_PALETTE=0x4000 };

static inline FcModelShade fc_model_shade(uint32_t command) {
    return (FcModelShade)((command>>4)&7);
}
static inline FcModelShade fc_model_fragment_shade(FcModelShade shade) {
    if (shade==FC_MODEL_VERTEX_MONO) return FC_MODEL_FACE_MONO;
    if (shade==FC_MODEL_VERTEX_RGB) return FC_MODEL_FACE_RGB;
    return shade;
}

/* Unlit surfaces use the corresponding face format. Tint expands
   intensity to RGB. Keep the vertex count and texture flag. Special
   RGB forces bit 3 on. A resume supplies its selected shade separately. */
static inline uint8_t fc_model_surface_command(uint8_t command,FcModelShade shade,int tinted) {
    uint8_t flags=command&0x8f;
    switch (shade) {
    case FC_MODEL_FLAT_MONO: return flags|(tinted?0x30:0x20);
    case FC_MODEL_FLAT_RGB: return flags|0x30;
    case FC_MODEL_FACE_MONO: return tinted?flags|0x30:command;
    case FC_MODEL_VERTEX_MONO: return tinted?flags|0x50:command;
    case FC_MODEL_SPECIAL_RGB: return flags|0x38;
    default: return command;
    }
}
/* Select by the final packet byte, including when a vertex pass
   reloads it from the caller. Fragments always use the base palette. */
static inline uint32_t fc_model_surface_palette_offset(uint32_t command) {
    FcModelShade shade=fc_model_shade(command);
    return shade==FC_MODEL_FACE_RGB || shade==FC_MODEL_VERTEX_RGB ||
           shade==FC_MODEL_SPECIAL_RGB ? FC_MODEL_RGB_PALETTE : 0;
}
/* Red stays at full intensity. Green and blue truncate independently. */
static inline uint8_t fc_model_tint_channel(uint32_t component) {
    return (uint8_t)component>>1;
}

/* The shape nibble is independent of the command group and reflection.
   Keep unknown shapes intact so the caller can reject them before dispatch. */
enum {
    FC_MODEL_TRIANGLE=3, FC_MODEL_QUAD, FC_MODEL_SQUARE, FC_MODEL_RECTANGLE,
    FC_MODEL_STRIP, FC_MODEL_FAN,
    FC_MODEL_REFLECT=0x8000, FC_MODEL_CAMERA=0x40, FC_MODEL_DEPTH_BIAS=256
};
typedef struct { uint32_t shape,group_mask; int reflected; } FcModelCommand;
static inline FcModelCommand fc_model_command(uint32_t word) {
    return (FcModelCommand){(word>>8)&15,1u<<((word>>12)&7),!!(word&FC_MODEL_REFLECT)};
}
static inline int fc_model_known_primitive(uint32_t shape) {
    return shape>=FC_MODEL_TRIANGLE && shape<=FC_MODEL_FAN;
}

/* Piece masks count backwards from the remaining commands, including
   the current one. At 32 the selected bit is bit zero of word one. */
typedef struct { uint32_t word,bit,mask; } FcModelPiece;
static inline FcModelPiece fc_model_piece(uint32_t remaining) {
    uint32_t bit=remaining&31;
    return (FcModelPiece){remaining>>5,bit,1u<<bit};
}
/* A part hierarchy uses frame zero for its bounds and geometry.
   Each part still samples its own channels at the live instance frame. */
typedef enum { FC_MODEL_RIGID, FC_MODEL_PARTS } FcModelGeometry;
static inline FcModelGeometry fc_model_geometry_path(uint32_t features) {
    return features&0x02000000 ? FC_MODEL_PARTS : FC_MODEL_RIGID;
}
static inline int fc_model_fixed_frame(uint32_t features) {
    return fc_model_geometry_path(features)==FC_MODEL_PARTS;
}
static inline int fc_model_bounds_visible(uint32_t clip_result) {
    return (uint8_t)clip_result==2;
}

/* Six halfwords in descriptor order. A set selector gives a signed
   constant. Otherwise add an unsigned channel offset to a signed frame
   in samples, with 32-bit wrap. The sample itself is signed. */
typedef enum {
    FC_MODEL_MOVE_X, FC_MODEL_MOVE_Y, FC_MODEL_MOVE_Z,
    FC_MODEL_TURN_X, FC_MODEL_TURN_Y, FC_MODEL_TURN_Z
} FcModelComponent;
typedef struct {
    uint32_t selector;
    int indexed;
    uint32_t index,constant;
} FcModelSample;
static inline FcModelSample fc_model_sample(FcModelComponent component,uint8_t selectors,
                                            uint16_t field,uint32_t frame) {
    uint32_t bit=32u>>component;
    if (selectors&bit) return (FcModelSample){bit,0,0,(uint32_t)(int16_t)field};
    return (FcModelSample){bit,1,frame+field,0};
}
static inline uint32_t fc_model_displacement(uint32_t value) {
    return value<<4;  /* one compact unit spans 16 world units */
}
static inline int fc_model_last_part(uint8_t selectors) {
    return (selectors&0x80)!=0;
}

typedef struct { uint32_t x,y,z; } FcModelVector;
typedef struct { uint32_t value,y_product,carry; } FcModelLightRow;
FcModelLightRow fc_model_light_row(FcModelVector axis,FcModelVector light);

static inline uint32_t fc_model_depth_bias(uint32_t instance_flags) {
    return instance_flags&8?0:FC_MODEL_DEPTH_BIAS;
}

/* Projected vertices can supply the two inside bits independently.
   A polygon requires their exact union. Other shapes only test near Z. */
enum { FC_MODEL_INSIDE_BOTH=0xc0, FC_MODEL_TOO_NEAR=1 };
static inline int fc_model_visible(uint32_t shape,uint32_t combined_codes) {
    if (shape==FC_MODEL_TRIANGLE || shape==FC_MODEL_QUAD)
        return combined_codes==FC_MODEL_INSIDE_BOTH;
    return fc_model_known_primitive(shape) && !(combined_codes&FC_MODEL_TOO_NEAR);
}

/* Facing uses the sign of a wrapping 32-bit determinant, including
   projected coordinates beyond the edges of the viewport. */
typedef struct { uint32_t first,second,determinant,backface; } FcModelCross;
FcModelCross fc_model_cross(uint32_t a,uint32_t b,uint32_t c);
/* The first triangle vertex gets one extra share. Both polygon depths
   round down, unlike the strip midpoint which truncates toward zero. */
static inline uint32_t fc_model_triangle_depth(uint32_t a,uint32_t b,uint32_t c) {
    return fc_asr32(6*a+5*(b+c),4);
}
static inline uint32_t fc_model_quad_depth(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    return fc_asr32(a+b+c+d,2);
}

typedef struct { uint32_t x,y; } FcModelXY;
typedef struct { FcModelXY corner[4]; } FcModelBillboard;
FcModelBillboard fc_model_billboard(FcModelXY center,uint32_t rx,uint32_t ry);
static inline uint32_t fc_model_radius(uint32_t extent,uint32_t depth) {
    return fc_ray_divide(extent<<12,depth);
}

/* Quantize the two radii separately before multiplying by the screen
   normal. A collapsed strip still draws, with both offsets zero. */
typedef struct { FcModelXY start,end; } FcModelStrip;
static inline FcModelStrip fc_model_strip_offsets(FcModelXY start,FcModelXY end,
                                                 uint32_t start_radius,uint32_t end_radius) {
    uint32_t nx=end.y-start.y,ny=start.x-end.x;
    uint32_t length=fc_ray_distance(nx,ny).metric;
    uint32_t a=fc_ray_divide(start_radius<<10,length);
    uint32_t b=fc_ray_divide(end_radius<<10,length);
    return (FcModelStrip){{fc_asr32(nx*a,10),fc_asr32(ny*a,10)},
                          {fc_asr32(nx*b,10),fc_asr32(ny*b,10)}};
}

FcModelVector fc_model_reflect(FcModelVector incident,FcModelVector normal);
static inline uint32_t fc_model_atlas(uint32_t value,uint32_t offset) {
    if ((int32_t)value<0) value=0;
    if (value>8063) value=8063;
    return (value>>6)+offset;
}

typedef struct { uint32_t x,y; } FcGlowPoint;
typedef struct { FcGlowPoint outer,left,right; } FcGlowStar;
uint32_t fc_glow_samples(uint32_t radius,uint32_t cap,int star);
FcGlowPoint fc_glow_quadrant(FcGlowPoint center,FcGlowPoint ray,unsigned quadrant);
FcGlowStar fc_glow_star(FcGlowPoint center,FcGlowPoint ray,unsigned shift,unsigned quadrant);

#endif
