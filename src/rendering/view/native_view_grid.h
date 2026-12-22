/* The two camera paths share one grid. X selects a row, Z a column.
   The tile test uses the nearest point of the actor's bounding square.
   An admitted actor occupies the cell containing the center instead. */
#ifndef FC_NATIVE_VIEW_GRID_H
#define FC_NATIVE_VIEW_GRID_H
#include "math/native_integer.h"

enum {
    FC_VIEW_TILES=5, FC_VIEW_CELLS=4*FC_VIEW_TILES, FC_VIEW_LIST_LIMIT=256,
    FC_SKIP_GRID=4, FC_GRID_WHEN_HIDDEN=0x100
};

/* Bound both camera windows even when the second precedes the first. */
typedef struct { uint32_t z, x, width, height; } FcContactArea;
static inline FcContactArea fc_contact_area(uint32_t origin,uint32_t far_z,
                                            uint32_t far_x,int single) {
    uint32_t z=(origin&255)*4,x=((origin>>8)&255)*4;
    if (single) return (FcContactArea){z,x,FC_VIEW_CELLS,FC_VIEW_CELLS};
    far_z*=4;
    far_x*=4;
    uint32_t left=z<far_z?z:far_z,top=x<far_x?x:far_x;
    uint32_t right=z>far_z?z:far_z,bottom=x>far_x?x:far_x;
    return (FcContactArea){left,top,right-left+FC_VIEW_CELLS,bottom-top+FC_VIEW_CELLS};
}

static inline uint32_t fc_contact_edge(uint32_t point,uint32_t eye,uint32_t radius) {
    uint32_t delta=point-eye;
    if ((int32_t)fc_magnitude32(delta)<=(int32_t)radius) return eye;
    return (int32_t)delta>0 ? point-radius : point+radius;
}

/* Each tile has 4 x 4 cells numbered from the high bit, Z first. */
static inline uint32_t fc_view_tile(uint32_t value,uint32_t first) {
    return fc_asr32(value,17)-first;
}
static inline uint32_t fc_contact_bit(uint32_t x,uint32_t z) {
    unsigned row=(x>>15)&3, column=(z>>15)&3;
    return 0x8000u>>(row*4+column);
}
static inline uint32_t fc_view_cell(uint32_t value,uint32_t origin) {
    return fc_asr32(value,15)-origin;
}
static inline int fc_view_contains(uint32_t cell,uint32_t count) {
    return (int32_t)cell>=0 && (int32_t)cell<(int32_t)count;
}
static inline int fc_contact_eligible(uint32_t flags,int visible) {
    return !(flags&FC_SKIP_GRID) && (visible || (flags&FC_GRID_WHEN_HIDDEN));
}
#endif
