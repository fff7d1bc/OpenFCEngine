/* Attachment locations are local signed halfword triples. Rigid models
   store vertex indices. Articulated models have a position per frame. */
#include "model_draw.h"
#include "rewrite_model_layout.h"
#include "native_packed.h"
#include "platform/records.h"

void fc_model_socket(uint32_t instance,uint32_t slot,void *out) {
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL);
    if (!model) {
        /* Preserve interleaved copies if destination overlaps the origin. */
        for (unsigned i=0;i<3;i++) {
            uint32_t value=fc_get_u32(instance+PC_SHAPE_ORIGIN+4*i);
            memcpy((uint8_t *)out+4*i,&value,sizeof value);
        }
        return;
    }
    uint32_t frame=(int16_t)fc_get_u16(instance+PC_SHAPE_FRAME);
    uint32_t point;
    if (fc_get_u32(model+PC_MODEL_FEATURES)&PC_MODEL_ARTICULATED) {
        uint32_t table=fc_get_u32(model+PC_MODEL_SHADE);
        uint32_t index=frame*fc_get_u32(table)+slot;
        point=table+4+8*index;
    } else {
        uint32_t vertices=fc_get_u32(model+PC_MODEL_VERTICES);
        uint32_t index=fc_get_u8(model+PC_MODEL_SOCKET_INDICES+slot);
        point=fc_get_u32(vertices+pc_model_frame_offset(frame))+4+8*index;
    }
    fc_model_point(fc_game_pointer(instance+PC_SHAPE_BASIS),fc_game_pointer(point),out);
}
