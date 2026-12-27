/* A section sphere encloses four quarter spheres. Each accepted quarter
   tests four smaller spheres to select the visible groups of tiles. */
#include "terrain.h"
#include "native_viewsvc.h"
#include "rewrite_view_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "math/native_geometry.h"
#include "platform/records.h"
#include "rendering/opengl/wide.h"

static int visible(const uint32_t center[3],uint32_t bounds) {
    uint32_t radius=(uint32_t)(int16_t)fc_get_u16(bounds)<<4;
    FcDepthTest test=fc_test_depth(FC_WORLD_VOLUME,center[2],radius);
    if (!test.visible) return 0;
    unsigned split=fc_get_u8(PC_SPLIT);
    uint32_t side=fc_frustum_side(FC_WORLD_VOLUME,split,center[0]);
    if (!fc_inside_plane(fc_wide_horizontal(side),fc_view_side_limit(test.depth,radius,split)))
        return 0;
    uint32_t height=fc_frustum_height(FC_WORLD_VOLUME,center[1]);
    return fc_inside_plane(height,fc_view_height_limit(test.depth,radius));
}

static uint32_t height_at(uint32_t bounds) {
    return fc_shift_signed((uint32_t)(int16_t)fc_get_u16(bounds+2),4);
}

static uint32_t quarters(const uint32_t origin[3],const uint32_t basis[9],uint32_t bounds) {
    /* Clockwise sampling visits the fourth record before the third. */
    static const unsigned order[]={1,2,4,3};
    uint32_t mask=0;
    for (unsigned i=0;i<4;i++) {
        unsigned q=order[i];
        uint32_t record=bounds+4*q,h=height_at(record),center[3];
        for (unsigned axis=0;axis<3;axis++) {
            uint32_t row=basis[axis],column=basis[6+axis];
            center[axis]=origin[axis]+fc_shift_signed(row+column,1)
                       +(q>2?row:0)+(!(q&1)?column:0)
                       +fc_shift_signed(basis[3+axis]*h,8);
        }
        mask|=(uint32_t)visible(center,record)<<q;
    }
    return mask;
}

static uint32_t section_mask(uint32_t section,const uint32_t origin[3],
                             const uint32_t basis[9],const uint32_t half[9]) {
    uint32_t bounds=section+0x374,h=height_at(bounds),center[3];
    for (unsigned axis=0;axis<3;axis++)
        center[axis]=origin[axis]+basis[axis]+basis[6+axis]+fc_shift_signed(basis[3+axis]*h,8);
    if (!visible(center,bounds)) return 0;
    uint32_t mask=1|quarters(origin,basis,bounds);
    for (unsigned i=0;i<4;i++) {
        unsigned q=i+1;
        if (!(mask&(1u<<q))) continue;
        uint32_t corner[3];
        for (unsigned axis=0;axis<3;axis++)
            corner[axis]=origin[axis]+(i&2?basis[axis]:0)+(i&1?basis[6+axis]:0);
        mask=fc_view_quarter_result(mask,q,quarters(corner,half,bounds+16*q));
    }
    return mask&30?fc_view_tile_mask(mask):0;
}

void fc_prepare_terrain(uint32_t z,uint32_t x,uint32_t table,uint32_t scaled[9]) {
    uint32_t camera=fc_get_u32(PC_VIEW);
    uint32_t delta[3]={(x<<17)-fc_get_u32(camera+PC_VIEW_EYE),0u-fc_get_u32(camera+PC_VIEW_EYE+4),
                       (z<<17)-fc_get_u32(camera+PC_VIEW_EYE+8)};
    uint32_t basis[9],half[9],start[3];
    memcpy(basis,fc_game_pointer(camera+PC_VIEW_MATRIX),sizeof basis);
    fc_transform_point(basis,delta,start);
    /* One section contains sixteen tiles. Round horizontal vectors toward
       their lower multiple of eight before deriving the smaller volumes.
       Height samples always use the full vertical scale. */
    for (unsigned i=0;i<9;i++) {
        int vertical=i>=3 && i<6;
        scaled[i]=vertical?basis[i]:fc_shift_signed(basis[i],3);
        if (!vertical) basis[i]&=~7u;
        half[i]=vertical?basis[i]:fc_shift_signed(basis[i],1);
    }
    for (unsigned row=0;row<FC_VIEW_TILES;row++) {
        for (unsigned col=0;col<FC_VIEW_TILES;col++) {
            uint32_t grid=fc_get_u32(PC_TERRAIN_GRID);
            uint32_t width=fc_get_u32(grid+PC_TERRAIN_WIDTH);
            uint32_t cell=fc_get_u32(grid+pc_terrain_cell_offset(x+row,z+col,width));
            uint32_t section=fc_get_u32(fc_get_u32(PC_TERRAIN_SECTIONS)+pc_terrain_section_offset(cell));
            uint32_t origin[3];
            for (unsigned i=0;i<3;i++) origin[i]=start[i]+2*row*basis[i]+2*col*basis[6+i];
            uint32_t record=table+pc_view_tile_offset(row,col);
            uint32_t mask=section_mask(section,origin,basis,half);
            fc_set_u32(record,mask);
            /* A culled section leaves its previous position and owner intact. */
            if (mask) {
                fc_set_u32(record+4,section);
                memcpy(fc_game_pointer(record+8),origin,sizeof origin);
            }
        }
    }
}
