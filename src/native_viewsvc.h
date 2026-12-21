#ifndef FC_NATIVE_VIEWSVC_H
#define FC_NATIVE_VIEWSVC_H

#include "native_projection.h"

uint32_t fc_view_quarter_result(uint32_t visible,unsigned quarter,uint32_t children);
typedef struct { uint32_t distance,reciprocal,negative; } FcViewRay;
FcViewRay fc_view_ray(uint32_t camera_y,uint32_t actor_y,uint32_t pitch);
uint32_t fc_view_tile_mask(uint32_t visible);

/* A visible 4 x 4 block in a 16 x 16 tile needs its right and bottom
   edges too. The caller passes the 16 visibility bits in the high half.
   The last corner row inherits the preceding row's bits. */
enum {
    FC_TERRAIN_GROUP=4, FC_TERRAIN_CORNERS=17, FC_TERRAIN_HEIGHTS=3,
    FC_TERRAIN_NEAR=1536
};
static inline uint32_t fc_terrain_row_bits(uint32_t mask,unsigned row) {
    return (mask<<(row&28))&0xf0000000u;
}

/* When the next block is hidden, the shared edge still needs one
   corner. Adjacent visible blocks handle their common edge once. */
typedef struct { uint32_t count,right_edge; } FcTerrainRun;
static inline FcTerrainRun fc_terrain_corner_run(uint32_t mask,uint32_t left_edge) {
    if (mask>>31) return (FcTerrainRun){FC_TERRAIN_GROUP,1};
    return (FcTerrainRun){left_edge,0};
}

/* Oriented terrain faces carry a draw bit for each camera side.
   At exactly zero distance both bits are required. */
static inline int fc_view_face_visible(uint32_t command,int32_t side) {
    uint32_t required=0;
    if (side>=0) required|=0x800;
    if (side<=0) required|=0x1000;
    return (command&required)==required;
}
#endif
