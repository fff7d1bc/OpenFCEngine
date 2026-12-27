/* A level owns a converted grid, two spatial indexes, view workspaces
   and an eight-sample-per-section flight height field. */
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/effects/animation_channels.h"
#include "level_terrain.h"
#include "rewrite_resource_layout.h"
#include "game_pool.h"
#include "native_lifetime.h"
#include "platform/records.h"
#include "math/native_vector.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/rewrite_draw_layout.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/texture_source.h"
#endif

enum { GRID_DESCRIPTOR=0x4a31a8, VIEW_WORK=0x4a3ab4 };

/* The PC clears the recorded allocation extent here, including padding. */
static uint32_t terrain_buffer(uint32_t field,uint32_t bytes) {
    uint32_t base=fc_pool_alloc(bytes,2);
    fc_set_u32(field,base);
    memset(fc_game_pointer(base),0,fc_get_u32(base-4));
    return base;
}

void fc_begin_level_terrain(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_texture_reset();
#endif
    memset(fc_game_pointer(PC_GRID_REMAINING),0,PC_GRID_CLOCK+1-PC_GRID_REMAINING);
    memset(fc_game_pointer(PC_VIEW_CENTERS),0,16);
    fc_set_u32(PC_PLATFORM_SUPPORT_COUNT,0);
    fc_set_u32(PC_FLIGHT_FIELD,0);
    fc_set_u8(PC_GRID_DYNAMIC,0);
    fc_set_u32(PC_TERRAIN_GRID,0);
    fc_set_u32(GRID_DESCRIPTOR,0);
    terrain_buffer(PC_TERRAIN_SECTIONS,4*FC_LEVEL_SECTION_COUNT);
    uint32_t points=terrain_buffer(PC_TERRAIN_POINTS,PC_TERRAIN_POINT_BYTES);
    fc_set_u32(PC_TERRAIN_MATERIALS,0);
    memset(fc_game_pointer(FC_DRAW_SHEETS),0,11*4);
    fc_set_u8(PC_LIGHT_GRID_COUNT,0);
    _Static_assert(4*PC_COBJ_BANK_BYTES<=PC_TERRAIN_POINT_BYTES,"Cobj banks fit in terrain scratch");
    fc_set_u32(PC_COBJ_VERTEX_BANK,points);
    fc_set_u32(PC_COBJ_NORMAL_BANK,points+PC_COBJ_BANK_BYTES);
    fc_set_u32(PC_COBJ_RADIUS_BANK,points+2*PC_COBJ_BANK_BYTES);
    fc_set_u32(PC_COBJ_REFERENCE_BANK,points+3*PC_COBJ_BANK_BYTES);
    fc_set_u32(PC_MODEL_SURFACES,0);
    fc_set_u32(PC_MODEL_PALETTES,0);
    fc_set_u32(PC_GRID_CELLS,0);
    for (uint32_t view=PC_VIEW_LISTS;view<GRID_DESCRIPTOR;view+=4)
        fc_set_u32(view,fc_pool_alloc(1024,2));
    fc_set_u32(VIEW_WORK,fc_pool_alloc(1024,2));
    for (uint32_t ring=PC_CONTACT_RINGS;ring<PC_CONTACT_RING_END;ring+=PC_CONTACT_RING_BYTES)
        fc_set_u8(ring,0);
}

static void release_if_present(uint32_t field) {
    uint32_t block=fc_get_u32(field);
    if (block) fc_pool_free(block);
}

void fc_end_level_terrain(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_texture_reset();
#endif
    release_if_present(PC_TERRAIN_SECTIONS);
    release_if_present(GRID_DESCRIPTOR);
    release_if_present(PC_TERRAIN_POINTS);
    for (uint32_t sheet=FC_DRAW_SHEETS;sheet<PC_TERRAIN_POINTS;sheet+=4)
        release_if_present(sheet);
    release_if_present(PC_FLIGHT_FIELD);
    release_if_present(PC_GRID_CELLS);
    for (uint32_t view=PC_VIEW_LISTS;view<GRID_DESCRIPTOR;view+=4)
        fc_pool_free(fc_get_u32(view));
    fc_pool_free(fc_get_u32(VIEW_WORK));
}

static uint32_t grid_scale(uint32_t span) {
    uint32_t half=fc_shift_signed(span,1);
    return half ? 54u*(0x80000000u/half) : 0;
}

static void clear_index(uint32_t field,uint32_t bytes) {
    uint32_t index=fc_pool_alloc(bytes,2);
    fc_set_u32(field,index);
    if (bytes) memset(fc_game_pointer(index),0,bytes);
}

void fc_load_level_grid(uint32_t descriptor) {
    fc_set_u32(GRID_DESCRIPTOR,descriptor);
    /* Keep the last GRDB in the descriptor and rewrite its origin in place. */
    uint32_t base=fc_get_u32(descriptor),bytes=fc_get_u32(descriptor+32),grid=0;
    for (uint32_t p=base;p-base<bytes;p+=fc_get_u32(p+4))
        if (fc_get_u32(p)==0x47524442) grid=p+12;
    fc_set_u32(PC_TERRAIN_GRID,grid);
    uint32_t z=fc_get_u32(grid+12),x=fc_get_u32(grid+16);
    fc_set_u32(grid+12,0u-x);
    fc_set_u32(grid+16,0);
    fc_set_u32(grid+20,0u-z);
    uint32_t columns=fc_get_u32(grid+PC_TERRAIN_WIDTH)-1;
    uint32_t rows=fc_get_u32(grid+PC_TERRAIN_HEIGHT)-1;
    uint32_t border=fc_get_u32(grid+PC_TERRAIN_BORDER);
    /* Even the far X bound uses the original Z component in PC maps. */
    uint32_t low_z=(border<<17)+z,high_z=((columns-border)<<17)+z;
    uint32_t low_x=(border<<17)+x,high_x=((rows-border)<<17)+z;
    fc_set_u32(PC_TERRAIN_LOW_Z,low_z);
    fc_set_u32(PC_TERRAIN_HIGH_Z,high_z);
    fc_set_u32(PC_TERRAIN_LOW_X,low_x);
    fc_set_u32(PC_TERRAIN_HIGH_X,high_x);
    fc_set_u32(PC_TERRAIN_SCALE_Z,grid_scale(high_z-low_z));
    fc_set_u32(PC_TERRAIN_SCALE_X,grid_scale(high_x-low_x));
    fc_set_u32(PC_GRID_FULL_WIDTH,4*columns);
    fc_set_u32(PC_GRID_FULL_HEIGHT,4*rows);
    uint32_t cells=columns*rows;
    fc_set_u32(PC_GRID_CELLS,fc_pool_alloc(16*cells,2));
    fc_set_u32(PC_SPRITE_ROWS,rows);
    fc_set_u32(PC_SPRITE_STRIDE,columns);
    clear_index(PC_SPRITE_GRID,4*cells);
    fc_set_u32(PC_PROP_ROWS,rows);
    fc_set_u32(PC_PROP_COLUMNS,columns);
    clear_index(PC_PROP_GRID,PC_PROP_CELL_BYTES*cells);
}

static uint32_t height_byte(uint32_t address) {
    return fc_get_u8(address);
}

void fc_build_flight_field(void) {
    uint32_t grid=fc_get_u32(PC_TERRAIN_GRID);
    uint32_t border=fc_get_u32(grid+PC_TERRAIN_BORDER);
    uint32_t stride=fc_get_u32(grid+PC_TERRAIN_WIDTH);
    uint32_t columns=stride-2*border+1;
    uint32_t rows=fc_get_u32(grid+PC_TERRAIN_HEIGHT)-2*border+1;
    uint32_t width=8*columns,height=8*rows;
    uint32_t scratch=fc_pool_alloc(width*height,1);
    uint32_t sections=fc_get_u32(PC_TERRAIN_SECTIONS);
    /* Each 17 by 17 section contributes 8 by 8 signed maxima. Its
       last row and column are shared with the neighbouring section. */
    for (uint32_t row=0;row<rows;row++) {
        for (uint32_t col=0;col<columns;col++) {
            uint32_t cell=pc_terrain_cell_offset(row+border-1,col+border-1,stride);
            uint32_t offset=pc_terrain_section_offset(fc_get_u32(grid+cell));
            uint32_t section=fc_get_u32(sections+offset);
            uint32_t out=scratch+8*(row*width+col);
            for (unsigned y=0;y<8;y++)
                for (unsigned x=0;x<8;x++)
                    fc_set_u8(out+y*width+x,fc_section_peak(height_byte,section+12+102*y+6*x));
        }
    }
    uint32_t field=fc_pool_alloc(width*height,2);
    for (uint32_t y=0;y<height;y++) {
        uint32_t row=scratch+y*width;
        uint32_t previous=y ? row-width : row;
        uint32_t next=y+1<height ? row+width : row;
        for (uint32_t x=0;x<width;x++) {
            int edge=x==0 ? -1 : x+1==width ? 1 : 0;
            FcFieldSample sample=fc_field_sample(height_byte,previous+x,row+x,next+x,edge);
            fc_set_u8(field+y*width+x,fc_field_height(sample));
        }
    }
    fc_pool_free(scratch);
    fc_set_u32(PC_FLIGHT_FIELD,field);
    fc_set_u32(PC_FLIGHT_FIELD_STRIDE,width);
    fc_set_u32(PC_FLIGHT_FIELD_LAST_ROW,height-2);
    fc_set_u32(PC_FLIGHT_FIELD_ORIGIN,(border<<17)-0x1e000);
}
