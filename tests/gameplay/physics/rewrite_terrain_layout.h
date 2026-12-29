/* PC terrain shared by the loader, world queries and both views. */
#ifndef FC_REWRITE_TERRAIN_LAYOUT_H
#define FC_REWRITE_TERRAIN_LAYOUT_H
#include <stdint.h>

/* These globals hold pointers. Area meshes share the terrain projection
   buffer for 17 by 17 corners, each with three 8-byte projected points.
   The model producer has its own point array at MODEL_POINTS. */
enum {
    PC_TERRAIN_SECTIONS=0x4a3060, PC_TERRAIN_GRID=0x4a31ac,
    PC_TERRAIN_POINTS=0x50dc4c, PC_TERRAIN_POINT_BYTES=6936
};

/* A section starts with a fixed header including the tile directory.
   Each tile stores a byte offset into the following face stream above
   its low four count bits. Collision, the map and both views share it. */
enum { PC_TERRAIN_TILE_DIRECTORY=972, PC_TERRAIN_SECTION_HEADER=1488 };

/* Each face shape selects four corner offsets and one packed byte.
   Its high bits describe the plane and the low three select a direction. */
enum { PC_TERRAIN_FACE_CORNERS=0x48c608, PC_TERRAIN_FACE_CLASSES=0x48c7c8 };

/* Mission setup arms one byte. The first actor record consumes it
   before decoding and builds the height field from the loaded grid.
   The last usable row leaves one more sample for interpolation. */
enum {
    PC_FLIGHT_FIELD_PENDING=0x4a2910,
    PC_FLIGHT_FIELD_ORIGIN=0x4a3ad8, PC_FLIGHT_FIELD_STRIDE=0x4a3adc,
    PC_FLIGHT_FIELD_LAST_ROW=0x4a3ae0, PC_FLIGHT_FIELD=0x4a3ae4
};

/* Player movement and the tactical map clamp to the same pairs of
   world coordinates. The radar projects the spans onto 54 cells. */
enum {
    PC_TERRAIN_LOW_Z=0x4a3ae8, PC_TERRAIN_HIGH_Z=0x4a3aec,
    PC_TERRAIN_LOW_X=0x4a3af0, PC_TERRAIN_HIGH_X=0x4a3af4,
    PC_TERRAIN_SCALE_Z=0x4a3af8, PC_TERRAIN_SCALE_X=0x4a3afc
};

/* The grid starts at GRDB + 12. X selects a row and Z a column.
   The first runtime cell skips the leading column at byte 32. Keep
   the full stored width as the stride, even for the narrower play area. */
enum {
    PC_TERRAIN_WIDTH=4, PC_TERRAIN_HEIGHT=8,
    PC_TERRAIN_BORDER=24, PC_TERRAIN_FIRST_CELL=36
};
static inline uint32_t pc_terrain_cell_offset(uint32_t row,uint32_t column,uint32_t width) {
    return PC_TERRAIN_FIRST_CELL+4*(row*width+column);
}

/* The section ID occupies bits 2 through 15. Keeping it in place
   gives its byte offset in the directory of four-byte pointers. */
static inline uint32_t pc_terrain_section_offset(uint32_t descriptor) {
    return descriptor&0xfffcu;
}
#endif
