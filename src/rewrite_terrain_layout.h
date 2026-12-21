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
