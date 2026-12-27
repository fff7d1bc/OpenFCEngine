#include "sockets.h"
#include "native_sockets.h"
#include "rewrite_model_layout.h"
#include "platform/records.h"
#include "math/native_rng.h"

static uint32_t local_vertex(uint32_t asset,uint32_t frame,unsigned selector,int alternate) {
    int articulated=fc_get_u32(asset+PC_MODEL_FEATURES)&PC_MODEL_ARTICULATED;
    if (alternate && !articulated) {
        uint32_t table=fc_get_u32(asset+PC_MODEL_VERTICES);
        uint32_t vertices=fc_get_u32(table+pc_model_frame_offset(frame));
        uint32_t index=fc_vertex_index(fc_random_secondary(),fc_get_u32(vertices));
        return vertices+4+8*index;
    }
    if (selector>=4) return fc_get_u32(asset+PC_MODEL_BOXES)+16*frame+8;
    if (articulated) {
        /* The selector admits this frame. Every admitted selector takes
           its first record, unlike the transformed model socket query. */
        uint32_t table=fc_get_u32(asset+PC_MODEL_SHADE);
        if (!table) return 0;
        uint32_t count=fc_get_u32(table);
        if ((int32_t)count<=(int32_t)selector) return 0;
        return table+4+8*frame*count;
    }
    uint32_t index=fc_get_u8(asset+PC_MODEL_SOCKET_INDICES+selector);
    if (index==255) return 0;
    uint32_t table=fc_get_u32(asset+PC_MODEL_VERTICES);
    return fc_get_u32(table+pc_model_frame_offset(frame))+4+8*index;
}

void fc_local_socket(uint32_t instance,uint8_t selector,uint8_t alternate,
                     volatile uint32_t point[3]) {
    uint32_t asset=fc_get_u32(instance+PC_SHAPE_MODEL);
    if (!asset) {
        for (unsigned i=0;i<3;i++) point[i]=fc_get_u32(instance+52+4*i);
        return;
    }
    uint32_t frame=(int16_t)fc_get_u16(instance+PC_SHAPE_FRAME);
    uint32_t vertex=local_vertex(asset,frame,selector,alternate);
    for (unsigned i=0;i<3;i++)
        point[i]=vertex?(uint32_t)(int16_t)fc_get_u16(vertex+2*i)<<4:0;
}
