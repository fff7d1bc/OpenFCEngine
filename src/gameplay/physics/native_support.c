/* Bounds and edge samples for triangle and quad floor tiles. */
#include "native_support.h"
#include "rewrite_terrain_layout.h"
#include "math/native_vector.h"
#include "math/native_integer.h"

uint32_t fc_surface_edge(uint32_t from,uint32_t to,uint32_t u) {
    return (from<<7)+fc_shift_signed((to-from)*u,9);
}

int fc_triangle_edges(unsigned plane,uint32_t a,uint32_t b,uint32_t c,
                      uint32_t u,uint32_t v,FcSurfaceEdges *edges) {
    int32_t sum=(int32_t)(u+v);
    if ((plane==0 && sum>65536) || (plane==1 && sum<65536) ||
        (plane==2 && (int32_t)u>(int32_t)v) || (plane==3 && (int32_t)u<(int32_t)v)) return 0;
    switch (plane) {
    case 0:case 2:
        edges->left=fc_surface_edge(a,b,u);
        edges->right=fc_surface_edge(c,b,u);
        break;
    case 1:
        edges->left=fc_surface_edge(c,a,u);
        edges->right=fc_surface_edge(c,b,u);
        break;
    case 3:
        edges->left=fc_surface_edge(a,b,u);
        edges->right=fc_surface_edge(a,c,u);
        break;
    default:
        edges->left=edges->right=u;
        break;
    }
    return 1;
}

uint32_t fc_height_delta(FcSurfaceEdges edges,uint32_t v) {
    return (edges.right-edges.left)*v;
}

int fc_inside_support_extent(uint32_t coordinate,uint32_t center,uint32_t radius) {
    uint32_t d=coordinate-(center<<4);
    uint32_t distance=fc_magnitude32(d);
    return (int32_t)distance<=(int32_t)(radius<<4);
}

FcFloorTile fc_floor_tile(uint32_t block,uint32_t x,uint32_t z) {
    uint32_t row=(x>>13)&15;
    uint32_t cell=row*16+((z>>13)&15);
    return (FcFloorTile){block+3*(cell+row+4),block+PC_TERRAIN_TILE_DIRECTORY+2*cell,
                         (z&8191)<<3,(x&8191)<<3};
}
