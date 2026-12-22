/* Run the camera and tile arithmetic without a graphics context. */
#include "rendering/view/native_viewsvc.h"
#include "rendering/view/native_terrain_material.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include <assert.h>
#include <stdio.h>

/* Walk the stored rows of a rectangular grid from its first sentinel.
   The last row is a border. Only the leading column of each remaining
   row is skipped. Positions and section pointers are byte offsets. */
static void terrain_cells(void) {
    uint32_t offset=32;
    for (unsigned x=0;x<6;x++) {
        offset+=4;
        for (unsigned z=0;z<8;z++,offset+=4)
            assert(pc_terrain_cell_offset(x,z,9)==offset);
    }
    assert(pc_terrain_cell_offset(2,3,9)==120);
    assert(pc_terrain_cell_offset(3,2,9)==152);
    assert(PC_TERRAIN_POINT_BYTES==17*17*3*8);
    for (unsigned id=0;id<16384;id++)
        for (unsigned flags=0;flags<4;flags++) {
            uint32_t descriptor=0xa55a0000u|(id<<2)|flags;
            assert(pc_terrain_section_offset(descriptor)==4*id);
        }
    printf("Grid width 9, X=2 Z=3 -> byte %u, section 5 -> byte %u.\n",
           (unsigned)pc_terrain_cell_offset(2,3,9),
           (unsigned)pc_terrain_section_offset(0xa55a0017u));
}

/* Mark the 25 corners touched by each visible block independently.
   Compare with the engine's forward scan for all 65,536 masks. */
static void terrain_edges(void) {
    for (uint32_t pattern=0;pattern<=UINT16_MAX;pattern++) {
        uint32_t rows[17]={0};
        for (int bit=0;bit<16;bit++) {
            if (!(pattern&(0x8000u>>bit))) continue;
            int x=4*(bit/4),z=4*(bit%4);
            for (int i=0;i<5;i++) rows[x+i]|=31u<<z;
        }
        uint32_t prior=0;
        unsigned corners=0;
        for (unsigned row=0;row<17;row++) {
            uint32_t bits=fc_terrain_row_bits(pattern<<16,row);
            uint32_t active=bits|prior,edge=0,visited=0;
            for (unsigned col=0;col<17;col+=4) {
                FcTerrainRun run=fc_terrain_corner_run(active,edge);
                assert(run.count<=4 && col+run.count<=17);
                corners+=run.count;
                visited|=((1u<<run.count)-1)<<col;
                edge=run.right_edge;
                active<<=1;
            }
            assert(visited==rows[row]);
            prior=bits;
        }
        if (pattern==0x8000 || pattern==0xc000) {
            int single=pattern==0x8000;
            assert(corners==(single?25u:45u));
            printf("%s visible on the tile, %u corners to visit.\n",
                   single?"One block":"Two neighboring blocks",corners);
        }
    }
}

int main(void) {
    terrain_cells();
    terrain_edges();
    for (unsigned flags=0;flags<=UINT16_MAX;flags++) {
        int positive=(flags&0x800)!=0,negative=(flags&0x1000)!=0;
        assert(fc_view_face_visible(flags,INT32_MIN)==negative);
        assert(fc_view_face_visible(flags,-1)==negative);
        assert(fc_view_face_visible(flags,0)==(positive && negative));
        assert(fc_view_face_visible(flags,1)==positive);
        assert(fc_view_face_visible(flags,INT32_MAX)==positive);
    }
    for (unsigned split=0;split<2;split++) {
        unsigned center=split?640:1280;
        assert(fc_view_side_limit(4096,128,split)==5*4096+(split?4096+48:2048+96));
        assert(fc_view_height_limit(4096,128)==15*4096+8192+222);
        for (unsigned margin=0;margin<=384;margin+=64) {
            assert(fc_view_column_mask(0u-margin-1,center,margin)==52);
            assert(fc_view_column_mask(0u-margin,center,margin)==50);
            assert(fc_view_column_mask(2*center+margin-1,center,margin)==50);
            assert(fc_view_column_mask(2*center+margin,center,margin)==56);
        }
    }
    assert(fc_view_row_mask(UINT32_MAX)==28);
    assert(fc_view_row_mask(0)==14);
    assert(fc_view_row_mask(1919)==14);
    assert(fc_view_row_mask(1920)==44);
    assert(fc_view_project_scale(0)==0x10000000);
    assert(fc_view_project_scale(4096)==65536);
    assert(fc_view_project_scale(0u-4096)==0u-65536);
    FcViewRay ray=fc_view_ray(4096,1000,65536);
    assert(ray.distance==4096 && ray.reciprocal==65536 && !ray.negative);
    ray=fc_view_ray(0u-4096,0u-2000,65536);
    assert(ray.distance==2096 && ray.negative);
    ray=fc_view_ray(4096,0u-1000,0u-65536);
    assert(ray.distance==5096 && ray.negative && ray.reciprocal==65536);
    assert(fc_view_ray(4096,1,1).reciprocal==0x80000000u);

    /* Repack all 65,536 possible visibility patterns from recursive
       quarter order into the row-major order consumed by the renderer. */
    for (unsigned pattern=0;pattern<65536;pattern++) {
        uint32_t mask=1;
        for (unsigned i=0;i<16;i++) {
            unsigned q=i/4,n=i%4;
            if (pattern&(1u<<i)) {
                unsigned row=(q/2)*2+n/2,column=(q%2)*2+n%2;
                mask|=1u<<(5+row*4+column);
            }
        }
        unsigned expect=0;
        for (unsigned i=0;i<16;i++)expect|=((pattern>>i)&1)<<(15-i);
        assert(fc_view_tile_mask(mask)==expect);
        assert(fc_view_tile_mask(mask&~1u)==0);

        FcTerrainColor color=fc_terrain_color(pattern);
        unsigned scale=(pattern&32768)?8:4;
        assert(color.r==((pattern>>10)&31)*scale);
        assert(color.g==((pattern>>5)&31)*scale);
        assert(color.b==(pattern&31)*scale);
    }
    return 0;
}
