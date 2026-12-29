#ifndef FC_NATIVE_MODELSVC_H
#define FC_NATIVE_MODELSVC_H
#include <stdint.h>
#include "math/native_integer.h"
#include "math/native_vector.h"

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

/* A part hierarchy uses frame zero for its bounds and geometry.
   Each part still samples its own channels at the live instance frame. */
typedef enum { FC_MODEL_RIGID, FC_MODEL_PARTS } FcModelGeometry;
static inline FcModelGeometry fc_model_geometry_path(uint32_t features) {
    return features&0x02000000 ? FC_MODEL_PARTS : FC_MODEL_RIGID;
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
static inline int fc_model_last_part(uint8_t selectors) {
    return (selectors&0x80)!=0;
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

#endif
