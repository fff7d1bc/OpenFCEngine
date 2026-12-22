#include "native_tactical.h"

#include "math/native_vector.h"

/* Products wrap to one word before the half-cell bias and signed shift. */
uint32_t fc_radar_value(uint32_t position,uint32_t origin,uint32_t scale) {
    return fc_shift_signed((position-origin)*fc_shift_signed(scale,8)+0x800000,24);
}

uint32_t fc_radar_cell(uint32_t value) {
    if ((int32_t)value<0) return 0;
    return value>53?53:value;
}

int fc_radar_intersects(uint32_t delta,uint32_t margin,uint32_t padded_extent) {
    return (int32_t)(delta+margin)>=0 && (int32_t)delta<(int32_t)padded_extent;
}

uint32_t fc_radar_project(uint32_t delta) {
    return fc_shift_signed(delta*80,13);
}

uint32_t fc_radar_middle(uint32_t a,uint32_t b) {
    return (uint32_t)((int32_t)(a+b)/2);
}

uint32_t fc_radar_depth(uint32_t heights) {
    uint32_t depth=1024-fc_shift_signed(heights,8);
    return (int32_t)depth>0?depth:1;
}

uint32_t fc_radar_label(uint32_t sum,uint32_t *upper) {
    /* The high product is also visible at the text call. */
    *upper=(uint32_t)((uint64_t)((int64_t)(int32_t)sum*0x2aaaaaab)>>32);
    return (uint32_t)((int32_t)sum/6)-4;
}

unsigned fc_radar_vertices(uint32_t x,uint32_t y,unsigned kind,uint16_t xy[8]) {
    /* Clockwise from the upper left. Triangles keep the fourth
       scratch pair from a previous primitive. */
    static const uint8_t index[5][4]={{0,1,3},{1,2,3},{0,2,3},{0,1,2},{0,1,2,3}};
    if (kind>4) return 0;
    unsigned count=kind==4?4:3;
    for (unsigned i=0;i<count;++i) {
        unsigned corner=index[kind][i];
        xy[2*i]=x+20*(corner==1 || corner==2);
        xy[2*i+1]=y+20*(corner>=2);
    }
    return count;
}
