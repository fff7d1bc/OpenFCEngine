/* Camera space to the PC's quarter-pixel screen. Host output resolution
   does not change these units. Packed model positions have four fewer
   fractional bits than the camera's full-width coordinates. */
#ifndef FC_NATIVE_PROJECTION_H
#define FC_NATIVE_PROJECTION_H
#include "math/native_integer.h"
#include "math/native_vector.h"

enum {
    FC_PROJECT_WIDTH=640*4, FC_PROJECT_HEIGHT=480*4,
    FC_PROJECT_QUAD_NEAR=64, FC_PROJECT_LIST_NEAR=1029
};
static inline uint32_t fc_projection_center(unsigned split) {
    return split?FC_PROJECT_WIDTH/4:FC_PROJECT_WIDTH/2;
}

enum FcProjectAxis { FC_PROJECT_X, FC_PROJECT_Y, FC_PROJECT_EXTENT };
static inline uint32_t fc_project_component(enum FcProjectAxis axis, uint32_t center,
                                            uint32_t value, uint32_t scale) {
    uint32_t product=fc_fixed_product(value,scale);
    if (axis==FC_PROJECT_X) return center+product;
    if (axis==FC_PROJECT_Y) return FC_PROJECT_HEIGHT/2-product;
    return product;
}

/* Model lists use two independent unsigned inside bits. Terrain uses
   signed three-way row and column masks and intersects them instead. */
static inline uint32_t fc_projection_code(uint32_t x,uint32_t y,uint32_t center,uint32_t margin) {
    unsigned code=x+margin<2*(center+margin)?0x40:0;
    return y<FC_PROJECT_HEIGHT?code|0x80:code;
}

enum FcFrustum { FC_PACKED_CENTER, FC_PACKED_VOLUME, FC_WORLD_VOLUME };
typedef struct {
    uint32_t depth, distance, near_plane;
    int visible;
} FcDepthTest;

/* Compare the center or the outer edge, as chosen by the caller. A point
   exactly on the near plane fails. The side and height planes include
   their edges. Keep the unsigned wrap and signed comparisons. */
static inline FcDepthTest fc_test_depth(enum FcFrustum kind,uint32_t z,uint32_t radius) {
    uint32_t depth=kind==FC_WORLD_VOLUME?z:z<<4;
    uint32_t distance=kind==FC_PACKED_CENTER?depth:depth+radius;
    uint32_t plane=kind==FC_PACKED_CENTER?4096:kind==FC_PACKED_VOLUME?1029:1536;
    return (FcDepthTest){depth,distance,plane,(int32_t)distance>(int32_t)plane};
}

static inline uint32_t fc_frustum_side(enum FcFrustum kind,unsigned split,uint32_t x) {
    unsigned shift=kind==FC_WORLD_VOLUME?4:8;
    return fc_magnitude32(x<<(shift+!!split));
}
static inline uint32_t fc_frustum_height(enum FcFrustum kind,uint32_t y) {
    return fc_magnitude32(y<<(kind==FC_WORLD_VOLUME?6:10));
}
static inline int fc_inside_plane(uint32_t magnitude,uint32_t limit) {
    return (int32_t)magnitude<=(int32_t)limit;
}

static inline uint32_t fc_view_side_limit(uint32_t depth,uint32_t radius,unsigned split) {
    unsigned scale=split?5:4;
    return (radius<<scale)+5*depth+fc_asr32(3*radius,scale-2);
}

static inline uint32_t fc_view_height_limit(uint32_t depth,uint32_t radius) {
    return 15*depth+(radius<<6)+fc_asr32(111*radius,6);
}

static inline uint32_t fc_view_project_scale(uint32_t depth) {
    return depth?(uint32_t)(0x10000000/(int32_t)depth):0x10000000;
}

static inline uint32_t fc_view_column_mask(uint32_t x,uint32_t center,uint32_t margin) {
    if ((int32_t)(x+margin)<0) return 52;
    return (int32_t)x<(int32_t)(center*2+margin)?50:56;
}

static inline uint32_t fc_view_row_mask(uint32_t y) {
    if ((int32_t)y<0) return 28;
    return (int32_t)y<FC_PROJECT_HEIGHT?14:44;
}
#endif
