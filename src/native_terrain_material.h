/* A terrain face uses the same material word on the map and in the world. */
#ifndef FC_NATIVE_TERRAIN_MATERIAL_H
#define FC_NATIVE_TERRAIN_MATERIAL_H
#include <stdint.h>

enum {
    FC_TERRAIN_FLAT=0, FC_TERRAIN_INDEXED=2, FC_TERRAIN_RGB=4,
    FC_TERRAIN_LIGHT_TRIANGLE=6, FC_TERRAIN_LIGHT_QUAD=7,
    FC_DRAW_PALETTE_ROW_32=32*512
};
typedef struct { uint8_t command; uint32_t palette_offset; } FcTerrainStyle;

/* The first three pairs share triangle and quad paths. Their dispatch
   labels identify the shading, and the live selector supplies the shape.
   RGB starts at row 32 of a 512-byte-per-row palette. */
static inline FcTerrainStyle fc_terrain_style(uint32_t material,unsigned style,uint32_t selector) {
    unsigned quad=(style<FC_TERRAIN_LIGHT_TRIANGLE?selector:style)&1;
    unsigned rgb=(style&~1u)==FC_TERRAIN_RGB;
    unsigned command=style<FC_TERRAIN_INDEXED?0xa3:rgb?0xd3:0xc3;
    return (FcTerrainStyle){.command=(command+quad)|((material>>9)&8),
                            .palette_offset=rgb?FC_DRAW_PALETTE_ROW_32:0};
}

typedef struct {
    uint32_t mask,shift,green;
    uint8_t r,g,b;
} FcTerrainColor;

/* Bit 15 doubles brightness. Keep the unmasked green intermediate as
   well as the three output bytes. Both callers use it in their frames. */
static inline FcTerrainColor fc_terrain_color(uint16_t packed) {
    unsigned bright=packed>>15;
    uint32_t shift=bright+2,mask=31u<<shift,green=packed>>(3-bright);
    return (FcTerrainColor){.mask=mask,.shift=shift,.green=green,
        .r=(packed>>(8-bright))&mask,.g=green&mask,.b=(packed<<shift)&mask};
}

/* The 16 by 16 light grid wraps at each edge independently. Row
   offsets already include the stride. */
typedef struct { uint32_t column,row,right,below; } FcTerrainCell;
static inline FcTerrainCell fc_terrain_cell(uint32_t tile) {
    return (FcTerrainCell){tile&15,tile&240,(tile+1)&15,(tile+16)&240};
}
/* Triangles visit corners in the order 1, 3, 2. These are separate
   decisions because the draw can resume after either of the first two. */
static inline uint32_t fc_terrain_first(uint32_t shape,uint32_t tile,FcTerrainCell cell) {
    return shape==1?(cell.row|cell.right):tile;
}
static inline uint32_t fc_terrain_third(uint32_t shape,uint32_t below,uint32_t column,uint32_t right) {
    return below|(shape==3?right:column);
}
static inline int fc_terrain_lower_middle(uint32_t shape) {
    return shape && shape!=3;
}
#endif
