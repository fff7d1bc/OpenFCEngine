/* PC record pools are shared by several effect types. A ribbon
   owner embeds one pool of forty leaves with the layout below. */
#ifndef FC_REWRITE_RIBBON_LAYOUT_H
#define FC_REWRITE_RIBBON_LAYOUT_H
#include "rewrite_effect_layout.h"

enum {
    PC_RECORD_STORAGE=0, PC_RECORD_ACTIVE=4, PC_RECORD_FREE=8,
    PC_RECORD_POOL_BYTES=12, PC_RECORD_NEXT=0
};

/* The descriptor stores three consecutive RGB triples, then the
   texture and the three stage durations. The owner transposes RGB. */
enum {
    PC_RIBBON_DEF_WIDTH=52, PC_RIBBON_DEF_GROWTH=54, PC_RIBBON_DEF_RGB=56,
    PC_RIBBON_DEF_TEXTURE=65, PC_RIBBON_DEF_TIMES=66, PC_RIBBON_DEF_SPACING=72,
    PC_RIBBON_DEF_YAW=74, PC_RIBBON_DEF_PITCH=76, PC_RIBBON_DEF_SPEED=78,
    PC_RIBBON_DEF_JITTER=80, PC_RIBBON_DEF_ACCELERATION=82,
    PC_RIBBON_DEF_DRAG=84, PC_RIBBON_DEF_FLAGS=86
};

/* The pose ends with a translation. The pool immediately follows it.
   Offset 108 is this owner's free head. Other effects use PC_FX_AUXILIARY. */
enum {
    RIBBON_LOCAL_POLICY=0x100,
    PC_RIBBON_BASIS_WORDS=9, PC_RIBBON_ORIGIN=4*PC_RIBBON_BASIS_WORDS,
    PC_RIBBON_OFFSET=40, PC_RIBBON_TRANSLATION=PC_FX_POSE+PC_RIBBON_ORIGIN,
    PC_RIBBON_POOL=100, PC_RIBBON_FIRST_LEAF=PC_RIBBON_POOL+PC_RECORD_ACTIVE,
    PC_RIBBON_WIDTH_RATE=112,     /* i16 */
    PC_RIBBON_TEXTURE=114,        /* i8 */
    PC_RIBBON_RED=115, PC_RIBBON_GREEN=118, PC_RIBBON_BLUE=121, /* 3 stages each */
    PC_RIBBON_RED_RATE=124, PC_RIBBON_GREEN_RATE=130, PC_RIBBON_BLUE_RATE=136,
    PC_RIBBON_FLAGS=142, PC_RIBBON_FLAGS_HIGH=143, PC_RIBBON_SPACING=144,
    PC_RIBBON_JITTER=148, PC_RIBBON_ACCELERATION=150, PC_RIBBON_DRAG=152,
    PC_RIBBON_FLOW=154,           /* 3 signed halfwords */
    PC_RIBBON_BYTES=160, PC_RIBBON_LEAVES=40
};

enum {
    PC_LEAF_NEXT=PC_RECORD_NEXT, PC_LEAF_X=4, PC_LEAF_Y=8, PC_LEAF_Z=12,
    PC_LEAF_RADIUS=16,            /* i16, 12 fractional bits */
    PC_LEAF_LIFE=18,              /* i8 */
    PC_LEAF_STAGE=20, PC_LEAF_RED=21, PC_LEAF_GREEN=22, PC_LEAF_BLUE=23,
    PC_LEAF_FLAGS=24, PC_LEAF_ANGLE=26, PC_LEAF_VELOCITY=28, /* 3 signed halfwords */
    PC_LEAF_VX=PC_LEAF_VELOCITY, PC_LEAF_VY=30, PC_LEAF_VZ=32,
    PC_LEAF_SPRITE=36, PC_LEAF_FIRST_FRAME=40, PC_LEAF_FRAME_COUNT=41,
    PC_LEAF_FRAME=42, PC_LEAF_INTERVAL=44, PC_LEAF_TIMER=46,
    PC_LEAF_BYTES=48
};

static inline uint32_t pc_ribbon_color(uint32_t owner,unsigned stage,unsigned channel) {
    return owner+PC_RIBBON_RED+3*channel+stage;
}
static inline uint32_t pc_ribbon_rate(uint32_t owner,unsigned stage,unsigned channel) {
    return owner+PC_RIBBON_RED_RATE+6*channel+2*stage;
}

/* Each UV component and extent occupies the low byte of a 32-bit word.
   Animated trails use the leaf frame as a signed table index. */
enum {
    PC_RIBBON_MATERIALS=0x48c568, PC_RIBBON_MATERIAL_BYTES=20,
    PC_RIBBON_SHEET=0, PC_RIBBON_U=4, PC_RIBBON_V=8,
    PC_RIBBON_U_SIZE=12, PC_RIBBON_V_SIZE=16
};
static inline uint32_t pc_ribbon_material(int8_t frame) {
    return PC_RIBBON_MATERIALS+PC_RIBBON_MATERIAL_BYTES*(uint32_t)frame;
}

_Static_assert(PC_RIBBON_TRANSLATION+12==PC_RIBBON_POOL &&
               PC_RIBBON_POOL+PC_RECORD_POOL_BYTES==PC_RIBBON_WIDTH_RATE,
               "ribbon pool follows the pose and precedes the width rate");
_Static_assert(PC_RIBBON_FLOW+6==PC_RIBBON_BYTES && PC_LEAF_TIMER+2==PC_LEAF_BYTES,
               "last fields fit the owner and leaf allocations");
#endif
