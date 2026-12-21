#ifndef FC_NATIVE_SUPPORT_H
#define FC_NATIVE_SUPPORT_H
#include <stdint.h>

typedef struct { uint32_t left,right; } FcSurfaceEdges;

/* Heights are signed bytes. The two interpolation passes use different
 * fixed-point units and truncate separately, including on a flat face. */
uint32_t fc_surface_edge(uint32_t from,uint32_t to,uint32_t u);
int fc_triangle_edges(unsigned plane,uint32_t a,uint32_t b,uint32_t c,
                      uint32_t u,uint32_t v,FcSurfaceEdges *edges);
uint32_t fc_height_delta(FcSurfaceEdges edges,uint32_t v);
int fc_inside_support_extent(uint32_t coordinate,uint32_t center,uint32_t radius);
typedef struct { uint32_t corners,column,u,v; } FcFloorTile;
FcFloorTile fc_floor_tile(uint32_t block,uint32_t x,uint32_t z);
#endif
