#ifndef FC_MODEL_INTERNAL_H
#define FC_MODEL_INTERNAL_H
#include "model_draw.h"
#include "rewrite_model_layout.h"
#include "rewrite_modelsvc_material.h"
#include "native_packed.h"
#include "platform/records.h"
#include "rendering/view/rewrite_view_layout.h"

static inline uint32_t fc_model_i16(uint32_t field) {
    return (uint32_t)(int16_t)fc_get_u16(field);
}
static inline uint32_t fc_model_allocate_packet(void) {
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    return packet;
}

extern const FcModelFields fc_model_fields;
void fc_model_surface(uint32_t command,uint32_t packet,uint32_t materials,uint32_t normals,int tinted);
void fc_model_piece_packets(uint32_t instance,uint32_t selection,uint32_t groups);

#endif
