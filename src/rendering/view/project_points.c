#include "project_points.h"
#include "native_projection.h"
#include "rewrite_view_layout.h"
#include "rendering/opengl/wide.h"
#include "platform/records.h"

void fc_project_points(void *points,uint8_t *masks,uint32_t count) {
    if ((int32_t)count<=0) return;
    uint8_t *point=points,*columns=NULL;
    unsigned display_margin=0;
    uint32_t center=fc_projection_center(fc_get_u8(PC_SPLIT));
    for (uint32_t i=0;i<count;i++,point+=PC_POINT_BYTES) {
        int16_t xyz[3];
        memcpy(xyz,point,sizeof xyz);
        uint32_t x=0,y=0,code=1;
        if (xyz[2]>FC_PROJECT_LIST_NEAR) {
            uint32_t scale=fc_view_project_scale(xyz[2]);
            x=fc_project_component(FC_PROJECT_X,center,xyz[0],scale);
            y=fc_project_component(FC_PROJECT_Y,center,xyz[1],scale);
            code=fc_projection_code(x,y,center,fc_wide_margin());
            uint16_t screen[2]={(uint16_t)x,(uint16_t)y};
            memcpy(point,screen,sizeof screen);
        }
        /* Display clipping uses full quarter pixels before narrowing.
           Model parts can submit their slices in any order. */
        if (!i) columns=fc_wide_model_columns(masks,count,&display_margin);
        if (columns) columns[i]=code==1?1:fc_projection_code(x,y,center,display_margin);
        masks[i]=code;
    }
}

enum FcPointClip fc_clip_point(const void *point,uint32_t radius,enum FcFrustum kind) {
    int16_t xyz[3];
    memcpy(xyz,point,sizeof xyz);
    FcDepthTest test=fc_test_depth(kind,xyz[2],radius);
    if (!test.visible) return FC_POINT_NEAR;
    unsigned split=fc_get_u8(PC_SPLIT);
    uint32_t side=fc_frustum_side(kind,split,xyz[0]);
    if (kind==FC_PACKED_VOLUME) side=fc_wide_horizontal(side);
    if (!fc_inside_plane(side,fc_view_side_limit(test.depth,radius,split))) return FC_POINT_OUTSIDE;
    uint32_t height=fc_frustum_height(kind,xyz[1]);
    return fc_inside_plane(height,fc_view_height_limit(test.depth,radius))?FC_POINT_INSIDE:FC_POINT_OUTSIDE;
}

void fc_project_quad(void *quad) {
    uint8_t *base=quad;
    int16_t depth;
    memcpy(&depth,base+PC_POINT_Z,2);
    if (depth<=FC_PROJECT_QUAD_NEAR) return;
    uint32_t scale=fc_view_project_scale(depth),center=fc_projection_center(fc_get_u8(PC_SPLIT));
    static const unsigned offsets[]={PC_POINT_X,PC_POINT_Y,PC_QUAD_WIDTH,PC_QUAD_HEIGHT};
    for (unsigned i=0;i<4;i++) {
        int16_t value;
        memcpy(&value,base+offsets[i],2);
        enum FcProjectAxis axis=i==0?FC_PROJECT_X:i==1?FC_PROJECT_Y:FC_PROJECT_EXTENT;
        uint16_t screen=fc_project_component(axis,center,value,scale);
        memcpy(base+offsets[i],&screen,2);
    }
}
