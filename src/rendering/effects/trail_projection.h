#ifndef FC_TRAIL_PROJECTION_H
#define FC_TRAIL_PROJECTION_H

#include "trail_layout.h"
#include "native_strand.h"
#include "native_ribbon.h"
#include "math/native_geometry.h"
#include "rendering/models/native_packed.h"
#include "rendering/view/project_points.h"
#include "rendering/view/rewrite_view_layout.h"
#include "platform/records.h"

static inline uint32_t fc_trail_point(unsigned i) {
    return PC_TRAIL_POINTS+i*PC_POINT_BYTES;
}

static inline void fc_project_trail(uint32_t camera,uint32_t pose,int local,unsigned count) {
    uint32_t view[12];
    const void *basis=fc_game_pointer(camera+PC_VIEW_MATRIX);
    if (local) {
        uint32_t delta[3];
        for (unsigned j=0;j<3;j++)
            delta[j]=fc_get_u32(pose+36+4*j)-fc_get_u32(camera+PC_VIEW_EYE+4*j);
        fc_transform_points(basis,fc_game_pointer(pose),view,3);
        fc_transform_point(basis,delta,view+9);
        basis=view;
    }
    void *points=fc_game_pointer(PC_TRAIL_POINTS);
    fc_model_batch(local?FC_MODEL_LOCAL:FC_MODEL_VECTOR,basis,points,points,count);
    fc_project_points(points,fc_game_pointer(PC_TRAIL_CLIP),count);
}

/* Both producers widen in screen space, using the previous point for
   perspective. Each producer applies its own clipping rule first. */
static inline void fc_trail_joint(unsigned index,unsigned previous,unsigned next,uint32_t radius) {
    uint32_t a=fc_trail_point(previous),b=fc_trail_point(next);
    int16_t depth=(int16_t)fc_get_u16(a+PC_POINT_Z);
    uint32_t width=fc_strand_projected_width(radius,depth);
    FcRibbonNormal normal=fc_ribbon_normal(fc_get_u16(a),fc_get_u16(a+2),fc_get_u16(b),fc_get_u16(b+2));
    FcStrandOffset offset=fc_strand_offset(normal.x,normal.y,width);
    fc_set_u16(PC_TRAIL_X+2*index,offset.span?offset.x:0);
    fc_set_u16(PC_TRAIL_Y+2*index,offset.span?offset.y:0);
}

#endif
