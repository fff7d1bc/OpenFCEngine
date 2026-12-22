/* Independent viewport and plane boundaries. The projection product
   rounds down before biasing the coordinate, including negative values. */
#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include "rendering/view/native_projection.h"
#include "rendering/view/native_viewclip.h"

static uint32_t product(int32_t value,int32_t scale) {
    int64_t p=(int64_t)value*scale;
    return (uint32_t)(p/65536-(p<0 && p%65536!=0));
}
static void components(void) {
    const int32_t values[]={INT32_MIN,-32768,-1029,-1,0,1,64,1029,32767,INT32_MAX};
    const int32_t scales[]={INT32_MIN,-65536,-1,0,1,65536,0x10000000,INT32_MAX};
    for (unsigned split=0;split<3;split++) {
        unsigned center=split?640:1280;
        assert(fc_projection_center(split)==center && viewclip_limit(split)==2*center-1);
        for (size_t i=0;i<sizeof values/sizeof *values;i++)
            for (size_t j=0;j<sizeof scales/sizeof *scales;j++) {
                int32_t value=values[i],scale=scales[j];
                uint32_t offset=product(value,scale);
                assert(fc_project_component(FC_PROJECT_X,center,value,scale)==center+offset);
                assert(fc_project_component(FC_PROJECT_Y,center,value,scale)==960-offset);
                assert(fc_project_component(FC_PROJECT_EXTENT,center,value,scale)==offset);
            }
    }
}

static void planes(void) {
    assert(FC_PROJECT_LIST_NEAR==1029 && FC_PROJECT_QUAD_NEAR==64);
    assert(!fc_test_depth(FC_WORLD_VOLUME,1535,1).visible);
    assert(fc_test_depth(FC_WORLD_VOLUME,1535,2).visible);
    assert(!fc_test_depth(FC_WORLD_VOLUME,INT32_MAX,1).visible);
    assert(fc_test_depth(FC_WORLD_VOLUME,UINT32_MAX,1538).visible);
    for (int i=INT16_MIN;i<=INT16_MAX;i++) {
        uint32_t packed=(uint32_t)i;
        uint32_t distance=i<0?(uint32_t)-i:(uint32_t)i;
        FcDepthTest center=fc_test_depth(FC_PACKED_CENTER,packed,4096);
        FcDepthTest volume=fc_test_depth(FC_PACKED_VOLUME,packed,5);
        assert(center.depth==packed*16 && center.distance==center.depth);
        assert(center.near_plane==4096 && center.visible==(i>256));
        assert(volume.depth==packed*16 && volume.distance==packed*16+5);
        assert(volume.near_plane==1029 && volume.visible==(i>64));
        for (unsigned split=0;split<=2;split++) {
            uint32_t side=distance*(split?512:256);
            assert(fc_frustum_side(FC_PACKED_CENTER,split,packed)==side);
            assert(fc_frustum_side(FC_WORLD_VOLUME,split,packed*16)==side);
        }
        assert(fc_frustum_height(FC_PACKED_VOLUME,packed)==1024*distance);
        assert(fc_frustum_height(FC_WORLD_VOLUME,packed*16)==1024*distance);
    }
    assert(fc_inside_plane(1,1) && !fc_inside_plane(2,1));
    assert(!fc_inside_plane(0,UINT32_MAX) && fc_inside_plane(UINT32_C(0x80000000),0));
}

static int code(int x,int y,int width) {
    return (x<0?1:x>=width?2:0)|(y<0?4:y>=1920?8:0);
}
static void clipping(void) {
    const int limits[]={INT16_MIN,-1,0,1,1279,1280,1919,1920,2559,2560,INT16_MAX};
    const int margins[]={0,128,214,256,427};
    const size_t count=sizeof limits/sizeof *limits;
    for (int width=1280;width<=2560;width+=1280) {
        for (size_t a=0;a<count;a++) for (size_t b=0;b<count;b++) {
            int x1=limits[a],y1=limits[b],c1=code(x1,y1,width);
            assert(fc_clip_axis(x1,width-1)==(uint32_t)(x1<0?0:x1>=width?width-1:x1));
            for (size_t i=0;i<sizeof margins/sizeof *margins;i++) {
                int margin=margins[i];
                unsigned inside=x1>=-margin && x1<width+margin;
                assert(fc_projection_code(x1,y1,width/2,margin)==
                       (inside*64u+(y1>=0 && y1<1920)*128u));
                assert(fc_view_column_mask(x1,width/2,margin)==(x1 < -margin?52:inside?50:56));
                assert(fc_view_row_mask(y1)==(y1<0?28:y1<1920?14:44));
            }
            for (size_t c=0;c<count;c++) for (size_t d=0;d<count;d++) {
                int x2=limits[c],y2=limits[d],c2=code(x2,y2,width);
                FcClipBounds x=fc_clip_bounds(x1,x2,x1>x2);
                FcClipBounds y=fc_clip_bounds(y1,y2,y1>y2);
                enum ViewLineDecision expect=(c1&c2)?VC_REJECT:(c1|c2)?VC_PARTIAL:VC_ACCEPT;
                enum ViewLineDecision got=fc_clip_offscreen(x,y)?VC_REJECT:fc_clip_window(x,y,width-1);
                assert(expect==got);
            }
        }
    }
    assert(fc_projection_code(INT32_MAX,1920,1280,427)==0);
    assert(fc_view_column_mask(INT32_MAX,1280,427)==52);
}

int main(void) {
    components();
    planes();
    clipping();
    return 0;
}
