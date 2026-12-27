/* A loose face carries one normal. Keep it with the projected points
   until both the packet and the impact depth tag have been published. */
#include "fragment_internal.h"
#include "effect_pose.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_modelsvc.h"
#include "rendering/models/native_packed.h"
#include "rendering/opengl/wide.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"

static void draw_face(uint32_t owner,uint32_t part) {
    unsigned corners=fc_get_u8(part+PART_KIND)&127;
    if (corners!=FC_MODEL_TRIANGLE && corners!=FC_MODEL_QUAD) return;
    uint32_t rotation[9],composite[12],delta[3];
    fc_rotate_axes(rotation,FC_WORLD_ROTATION,(int16_t)fc_get_u16(part+PART_PITCH),
                   (int16_t)fc_get_u16(part+PART_YAW),0,pc_quarter_wave());
    uint32_t camera=fc_get_u32(PC_VIEW),center=fc_fragment_position(part);
    for (unsigned j=0;j<3;j++)
        delta[j]=fc_get_u32(center+4*j)-fc_get_u32(camera+PC_VIEW_EYE+4*j);
    const uint32_t *basis=fc_game_pointer(camera+PC_VIEW_MATRIX);
    fc_transform_point(basis,delta,composite+9);
    fc_transform_points(basis,rotation,composite,3);
    FcProjectedPoint points[5]={{0}};
    uint8_t masks[4];
    fc_model_batch(FC_MODEL_LOCAL,composite,fc_game_pointer(part),points,corners);
    fc_project_points(points,masks,corners);
    if ((masks[0]|masks[1]|masks[2]|masks[corners-1])!=FC_MODEL_INSIDE_BOTH) return;
    memcpy(points+4,fc_game_pointer(part+PART_NORMAL),sizeof *points);
    uint32_t material=fc_get_u32(owner+FRAGMENT_MATERIALS)+fc_get_u16(part+PART_MATERIAL);
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    if (fc_draw_fragment(corners,fc_get_u8(part+PART_STYLE),material,points))
        fc_wide_fragment_depth(packet,fc_get_u32(owner+PC_FX_ATTACHMENT),points,corners);
}

static int textured(uint32_t link) {
    return link && (fc_get_u8(link+PC_FX_LINK_U_SHIFT) || fc_get_u8(link+PC_FX_LINK_V_SHIFT));
}

void fc_draw_fragments(uint32_t first,const void *eye) {
    for (uint32_t owner=first;owner;owner=fc_get_u32(owner+PC_FX_NEXT)) {
        if ((fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER) ||
            (fc_get_u8(owner+FRAGMENT_FLAGS)&(FC_FRAGMENT_MODEL|FC_FRAGMENT_BREAKUP))) continue;
        uint32_t pose=fc_effect_source_pose(owner),delta[3];
        memcpy(delta,eye,sizeof delta);
        for (unsigned j=0;j<3;j++) delta[j]=fc_get_u32(pose+36+4*j)-delta[j];
        if ((int32_t)fc_vector_length(delta)>=0x20000) continue;
        uint32_t part=fc_get_u32(owner+FRAGMENT_HEAD);
        uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
        if (textured(link))
            fc_set_model_uv(fc_get_u8(link+PC_FX_LINK_U_SHIFT),fc_get_u8(link+PC_FX_LINK_V_SHIFT));
        for (;part;part=fc_get_u32(part+PART_NEXT)) draw_face(owner,part);
        if (textured(fc_get_u32(owner+PC_FX_ATTACHMENT))) fc_set_model_uv(0,0);
    }
}
