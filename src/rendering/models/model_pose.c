/* Compose the camera, selected animation frame and articulated pieces
   before projecting the model's packed points into shared draw storage. */
#include "model_internal.h"
#include "model_joint.h"
#include "rewrite_modelsvc_pose.h"
#include "rendering/view/project_points.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"

void fc_set_model_uv(uint32_t u,uint32_t v) {
    fc_set_u16(FC_MODEL_UV_SHIFT,u|(v<<8));
}

void fc_model_view(uint32_t pose,volatile uint32_t out[12]) {
    uint32_t translation=pose+PC_MATRIX_X;
    PcModelView view=pc_model_relative(&fc_model_fields,translation,fc_get_u32(PC_VIEW));
    uint32_t camera=fc_get_u32(PC_VIEW);
    fc_transform_points(fc_game_pointer(camera+PC_VIEW_MATRIX),fc_game_pointer(pose),out,4);
    pc_model_restore(&fc_model_fields,translation,view.saved);
}

static FcModelVector vector(uint32_t address) {
    return (FcModelVector){fc_get_u32(address),fc_get_u32(address+4),fc_get_u32(address+8)};
}

static void rigid(uint32_t model,uint32_t frame,uint32_t points,uint32_t masks) {
    FcModelVector light=vector(MODEL_BASE_LIGHT);
    for (unsigned i=0;i<3;i++) {
        FcModelVector axis=vector(MODEL_TRANSFORMS+12*i);
        fc_set_u32(MODEL_LIGHT+4*i,fc_model_light_row(axis,light).value);
    }
    uint32_t offset=pc_model_frame_offset(frame);
    uint32_t normals=fc_get_u32(model+PC_MODEL_NORMALS);
    fc_set_u32(MODEL_NORMALS,fc_get_u32(normals+offset)+4);
    uint32_t vertices=fc_get_u32(model+PC_MODEL_VERTICES);
    uint32_t block=fc_get_u32(vertices+offset),count=fc_get_u32(block);
    fc_set_u32(MODEL_VERTEX_BASE,block+4);
    fc_model_batch(FC_MODEL_LOCAL,fc_game_pointer(MODEL_TRANSFORMS),fc_game_pointer(block+4),
                   fc_game_pointer(points),count);
    fc_project_points(fc_game_pointer(points),fc_game_pointer(masks),count);
}

/* Each slot inherits the preceding slot's origin. Slot zero is the
   camera-relative model transform, or identity for detached pieces. */
static uint32_t part_pose(uint32_t descriptor,uint32_t channels,uint32_t frame) {
    PcModelSlot slot=pc_model_slot(MODEL_TRANSFORMS,fc_get_u8(descriptor+PC_MODEL_SLOT));
    uint32_t local[12];
    fc_joint_pose(descriptor,channels,frame,FC_DRAW_CHANNELS,local);
    fc_apply_joint(fc_game_pointer(slot.parent),local,fc_game_pointer(slot.matrix));
    return slot.matrix;
}

static void piece_pose(uint32_t motion,uint32_t posed,const uint32_t view[12],uint32_t out[12]) {
    uint32_t local[12],composed[12];
    uint32_t x=fc_model_i16(motion+PC_PIECE_TURN_X),y=fc_model_i16(motion+PC_PIECE_TURN_Y);
    fc_rotate_axes(local,FC_ATTACHMENT_ROTATION,x,y,0,pc_quarter_wave());
    for (unsigned i=0;i<3;i++) local[9+i]=fc_model_displacement(fc_model_i16(motion+2*i));
    fc_transform_points(local,fc_game_pointer(posed),composed,4);
    for (unsigned i=9;i<12;i++) composed[i]+=local[i];
    fc_transform_points(view,composed,out,4);
    for (unsigned i=9;i<12;i++) out[i]+=view[i];
}

static void part_geometry(uint32_t model,uint32_t descriptor,const uint32_t matrix[12],
                          uint32_t points,uint32_t masks) {
    unsigned first=fc_get_u8(descriptor+PC_MODEL_NORMAL_START);
    unsigned count=fc_get_u8(descriptor+PC_MODEL_NORMAL_COUNT);
    PcModelRange range=pc_model_range(PC_MODEL_NORMAL_DATA,first,count);
    uint32_t block=fc_get_u32(fc_get_u32(model+PC_MODEL_NORMALS)+4);
    uint32_t source=pc_model_source(block,range);
    fc_model_batch(FC_MODEL_VECTOR,matrix,fc_game_pointer(source),fc_game_pointer(range.destination),count);

    first=fc_get_u8(descriptor+PC_MODEL_POINT_START);
    count=fc_get_u8(descriptor+PC_MODEL_POINT_COUNT);
    range=pc_model_range(points,first,count);
    block=fc_get_u32(fc_get_u32(model+PC_MODEL_VERTICES)+4);
    source=pc_model_source(block,range);
    fc_model_batch(FC_MODEL_LOCAL,matrix,fc_game_pointer(source),fc_game_pointer(range.destination),count);

    /* A transform can update the clip start. */
    PcModelClip clip=pc_model_clip(points,masks,fc_get_u8(descriptor+PC_MODEL_POINT_START));
    fc_project_points(fc_game_pointer(clip.points),fc_game_pointer(clip.masks),count);
}

static void articulate(uint32_t instance,uint32_t model,uint32_t motion,const uint32_t *view) {
    uint32_t masks=fc_get_u32(MODEL_CLIP);
    if (view) {
        for (unsigned i=0;i<PC_MATRIX_BYTES;i+=4)
            fc_set_u32(MODEL_TRANSFORMS+i,fc_get_u32(PC_MODEL_IDENTITY+i));
    }
    uint32_t points=fc_get_u32(MODEL_POINTS);
    uint32_t vertices=fc_get_u32(fc_get_u32(model+PC_MODEL_VERTICES)+4);
    FcModelVector light=vector(MODEL_BASE_LIGHT);
    fc_set_u32(MODEL_VERTEX_BASE,vertices+4);
    uint32_t descriptor=fc_get_u32(model+PC_MODEL_HIERARCHY);
    fc_set_u32(MODEL_NORMALS,PC_MODEL_NORMAL_DATA);
    fc_set_u32(MODEL_LIGHT,light.x);
    fc_set_u32(MODEL_LIGHT+4,light.y);
    fc_set_u32(MODEL_LIGHT+8,light.z);
    for (;;) {
        uint32_t channels=fc_get_u32(model+PC_MODEL_POSE_CHANNELS);
        uint32_t pose=part_pose(descriptor,channels,fc_model_i16(instance+PC_SHAPE_FRAME));
        uint32_t moving[12];
        const uint32_t *matrix=fc_game_pointer(pose);
        if (view) {
            piece_pose(motion,pose,view,moving);
            motion+=PC_PIECE_MOTION_BYTES;
            matrix=moving;
        }
        part_geometry(model,descriptor,matrix,points,masks);
        if (fc_model_last_part(fc_get_u8(descriptor+PC_MODEL_SELECTORS))) break;
        descriptor+=PC_MODEL_DESCRIPTOR_BYTES;
    }
}

int fc_admit_model(uint32_t instance,const void *attributes,uint32_t groups) {
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL);
    if (!model || (*(const uint8_t *)attributes&32)) return 0;
    uint32_t features=fc_get_u32(model+PC_MODEL_FEATURES);
    uint32_t frame=fc_model_fixed_frame(features)?0:fc_model_i16(instance+PC_SHAPE_FRAME);
    fc_model_view(instance+PC_SHAPE_BASIS,fc_game_pointer(MODEL_TRANSFORMS));

    /* Bounds use the live model pointer after composition. The original
       resource still supplies the geometry on acceptance. */
    uint32_t current=fc_get_u32(instance+PC_SHAPE_MODEL),boxes=fc_get_u32(current+PC_MODEL_BOXES);
    int16_t bound[4];
    fc_model_batch(FC_MODEL_LOCAL,fc_game_pointer(MODEL_TRANSFORMS),
                   fc_game_pointer(pc_contact_boxes(boxes,frame)),bound,1);
    uint32_t radius=fc_get_u32(instance+PC_SHAPE_VOLUME_RADIUS);
    if (fc_clip_point(bound,radius,FC_PACKED_VOLUME)!=FC_POINT_INSIDE) return 0;
    if (fc_model_geometry_path(fc_get_u32(model+PC_MODEL_FEATURES))==FC_MODEL_PARTS)
        articulate(instance,model,0,NULL);
    else rigid(model,frame,fc_get_u32(MODEL_POINTS),fc_get_u32(MODEL_CLIP));
    uint32_t flags;
    memcpy(&flags,attributes,sizeof flags);
    fc_model_packets(instance,(flags>>25)&1,groups);
    return 1;
}

void fc_draw_model_pieces(uint32_t instance,uint32_t groups,uint32_t motion,uint32_t selection) {
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL),view[12];
    fc_model_view(instance+PC_SHAPE_BASIS,view);
    articulate(instance,model,motion,view);
    fc_model_piece_packets(instance,selection,groups);
}
