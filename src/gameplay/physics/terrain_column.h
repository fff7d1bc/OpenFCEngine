#ifndef FC_TERRAIN_COLUMN_H
#define FC_TERRAIN_COLUMN_H
#include "native_support.h"
#include "rewrite_terrain_layout.h"
#include "platform/records.h"

/* One terrain column owns a variable list of surfaces and wall spans. */
enum {
    FC_COLUMN_CORNERS=0x48c608, FC_COLUMN_PLANES=0x48c7c8,
    FC_COLUMN_MATERIALS=0x370, FC_COLUMN_TILE_LIST=0x5d0, FC_COLUMN_MAX_FACES=15, FC_COLUMN_LAST_TRIANGLE=59,
    FC_COLUMN_LAST_SURFACE=70
};

typedef struct {
    FcFloorTile tile;
    uint32_t block,first,count;
} FcTerrainColumn;

static inline int fc_terrain_column(uint32_t x,uint32_t z,FcTerrainColumn *column) {
    if ((int32_t)x<0 || (int32_t)z<0) return 0;
    uint32_t grid=fc_get_u32(PC_TERRAIN_GRID);
    uint32_t width=fc_get_u32(grid+PC_TERRAIN_WIDTH);
    uint32_t height=fc_get_u32(grid+PC_TERRAIN_HEIGHT);
    uint32_t row=x>>17,col=z>>17;
    if ((int32_t)col>=(int32_t)(width-1) || (int32_t)row>=(int32_t)(height-1)) return 0;
    uint32_t cell=fc_get_u32(grid+pc_terrain_cell_offset(row,col,width));
    uint32_t sections=fc_get_u32(PC_TERRAIN_SECTIONS);
    uint32_t block=fc_get_u32(sections+pc_terrain_section_offset(cell));
    FcFloorTile tile=fc_floor_tile(block,x,z);
    uint32_t list=fc_get_u16(tile.column);
    *column=(FcTerrainColumn){tile,block,block+FC_COLUMN_TILE_LIST+(list>>4),list&FC_COLUMN_MAX_FACES};
    return column->count!=0;
}

static inline uint32_t fc_terrain_corner(FcFloorTile tile,unsigned shape,unsigned index) {
    uint32_t offset=fc_get_u8(FC_COLUMN_CORNERS+4*shape+index);
    return (uint32_t)(int8_t)fc_get_u8(tile.corners+offset);
}

#endif
