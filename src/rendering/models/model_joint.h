/* Rendering and player attachments use the same local transform. An
   animated field indexes a channel relative to the selected frame.
   The player rig reads that index as signed, the model pass as unsigned. */
#ifndef FC_MODEL_JOINT_H
#define FC_MODEL_JOINT_H
#include "rewrite_model_layout.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

typedef enum { FC_DRAW_CHANNELS, FC_PLAYER_CHANNELS } FcChannelIndex;

static inline uint32_t fc_joint_sample(uint32_t descriptor,uint32_t channels,uint32_t frame,
                                       uint8_t selectors,FcModelComponent component,FcChannelIndex type) {
    uint16_t field=fc_get_u16(descriptor+pc_model_component_offset(component));
    FcModelSample sample=fc_model_sample(component,selectors,field,frame);
    if (!sample.indexed) return sample.constant;
    uint32_t index=type==FC_PLAYER_CHANNELS?frame+(int16_t)field:sample.index;
    return (uint32_t)(int16_t)fc_get_u16(channels+2*index);
}

static inline void fc_joint_pose(uint32_t descriptor,uint32_t channels,uint32_t frame,
                                 FcChannelIndex type,uint32_t out[12]) {
    uint8_t selectors=fc_get_u8(descriptor+PC_MODEL_SELECTORS);
    uint32_t z=fc_joint_sample(descriptor,channels,frame,selectors,FC_MODEL_TURN_Z,type);
    uint32_t y=fc_joint_sample(descriptor,channels,frame,selectors,FC_MODEL_TURN_Y,type);
    uint32_t x=fc_joint_sample(descriptor,channels,frame,selectors,FC_MODEL_TURN_X,type);
    fc_rotate_axes(out,FC_ATTACHMENT_ROTATION,x,y,z,pc_quarter_wave());
    for (unsigned i=0;i<3;i++) {
        uint32_t value=fc_joint_sample(descriptor,channels,frame,selectors,FC_MODEL_MOVE_X+i,type);
        out[9+i]=fc_model_displacement(value);
    }
}

static inline void fc_apply_joint(const uint32_t parent[12],const uint32_t local[12],uint32_t out[12]) {
    fc_transform_points(parent,local,out,4);
    for (unsigned i=9;i<12;i++) out[i]+=parent[i];
}
#endif
