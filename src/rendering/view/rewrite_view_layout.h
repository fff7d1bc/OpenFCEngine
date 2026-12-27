/* PC camera and projected point boundary. The split gate is one byte.
   Projected coordinates and depth are signed 16-bit. */
#ifndef FC_REWRITE_VIEW_LAYOUT_H
#define FC_REWRITE_VIEW_LAYOUT_H
#include "native_view_grid.h"
#include <stdint.h>

/* Each selectable mode points at a list of preset indices and supplies
   the flags used while following the player. A preset holds two angles,
   an adjustable height and a three-word offset. */
enum {
    PC_CAMERA_PRESETS=0x48c2a8, PC_CAMERA_PRESET_BYTES=20,
    PC_PRESET_YAW=0, PC_PRESET_PITCH=2, PC_PRESET_HEIGHT=4, PC_PRESET_OFFSET=8,
    PC_CAMERA_MODES=0x48c468, PC_CAMERA_MODE_BYTES=8,
    PC_MODE_CHOICES=0, PC_MODE_FLAGS=4
};
enum {
    FC_CAMERA_RISE=1, FC_CAMERA_FIXED_YAW=2,
    FC_CAMERA_PROBE=4, FC_CAMERA_REGION=8
};
static inline uint32_t pc_camera_preset(uint32_t index) {
    return PC_CAMERA_PRESETS+PC_CAMERA_PRESET_BYTES*index;
}
static inline uint32_t pc_camera_mode(uint32_t mode) {
    return PC_CAMERA_MODES+PC_CAMERA_MODE_BYTES*mode;
}

enum {
    /* The results board also selects a player through the camera index. */
    PC_CAMERA_INDEX=0x511d20, PC_VIEW=0x511f48, PC_SPLIT=0x511f54,
    PC_POINT_X=0, PC_POINT_Y=2, PC_POINT_Z=4, PC_POINT_MASK=7,
    PC_POINT_BYTES=8, PC_QUAD_WIDTH=8, PC_QUAD_HEIGHT=10
};

enum { PC_VIEW_HEAD=0x4a1d44, PC_VIEW_SERIAL=0x4a1d48 };

/* Byte offsets in the camera selected by PC_VIEW. Placement writes
   the position at offset zero and again at PC_VIEW_EYE. */
enum {
    PC_VIEW_ROLL=24, PC_VIEW_PITCH=28, PC_VIEW_YAW=32,
    PC_VIEW_MATRIX=40,               /* world to camera */
    PC_VIEW_BASIS=88,                /* camera to world */
    PC_VIEW_FORWARD=PC_VIEW_BASIS+24, PC_VIEW_EYE=124,
    PC_VIEW_ID=136, PC_VIEW_NEXT=140, PC_VIEW_PREVIOUS=144, PC_VIEW_BYTES=148,
    PC_VIEW_EYE_FROM_MATRIX=PC_VIEW_EYE-PC_VIEW_MATRIX
};

/* Each camera owns a 5 x 5 table of mask, section and position.
   The center words and packed origin bytes both store Z before X. */
enum {
    PC_VIEW_LISTS=0x4a31a0, PC_VIEW_COUNTS=0x4a3ac0,
    PC_VIEW_CENTERS=0x4a39b8, PC_VIEW_ORIGINS=0x4a3b00,
    PC_VIEW_FIELDS=0x50dc80, PC_VIEW_TILE_BYTES=20,
    PC_VIEW_STRIDE=FC_VIEW_TILES*FC_VIEW_TILES*PC_VIEW_TILE_BYTES
};
/* Map sections can share one animated light grid. The signed section
   slot is -1 when absent. Scroll rates are signed bytes per axis. */
enum {
    PC_SECTION_LIGHT_GRID=879, PC_SECTION_SCROLL_U=968, PC_SECTION_SCROLL_V=969,
    PC_LIGHT_GRID_COUNT=0x50dc60, PC_LIGHT_GRID_CURRENT=0x50dc61,
    PC_LIGHT_GRIDS=0x50dc64
};
static inline uint32_t pc_view_tile_offset(uint32_t row,uint32_t column) {
    return PC_VIEW_TILE_BYTES*(FC_VIEW_TILES*row+column);
}
static inline uint32_t pc_view_record(uint32_t view,uint32_t row,uint32_t column) {
    return PC_VIEW_FIELDS+PC_VIEW_STRIDE*view+pc_view_tile_offset(row,column);
}

/* The cameras share one grid. The loader allocates four by four cells
   per section and keeps the full extents for Precinct Assault. Each tick
   uses the start of that allocation for its active rectangle. A cell
   holds the first node index in one byte, zero for empty. Each node
   stores an actor and a full next pointer. */
enum {
    PC_GRID_NEXT=0x4a3024, PC_GRID_Z=0x4a3028, PC_GRID_X=0x4a302c,
    PC_GRID_WIDTH=0x4a3030, PC_GRID_HEIGHT=0x4a3034,
    PC_GRID_FULL_WIDTH=0x4a3038, PC_GRID_FULL_HEIGHT=0x4a303c,
    PC_GRID_CELLS=0x4a31b0, PC_GRID_NODES=0x4a31b8, PC_GRID_NODE_BYTES=8
};
static inline uint32_t pc_grid_node(uint32_t index) {
    return PC_GRID_NODES+index*PC_GRID_NODE_BYTES;
}
#endif
