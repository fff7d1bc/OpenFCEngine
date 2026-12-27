#ifndef FC_SOFTWARE_PACKET_STORE_H
#define FC_SOFTWARE_PACKET_STORE_H

#include "platform/records.h"
#include "native_drawpacket.h"
#include "rendering/rewrite_draw_layout.h"

enum {
    DP_BUCKETS=0x499ad0, DP_COUNT=0x499af4, DP_RECIP=0x499b08,
    DP_ROTATION=0x499b24, DP_UV_SCALE=0x4845f0, DP_MULTIPLY=0x48da20,
    DP_WIDTH=0x49fb70, DP_HEIGHT=0x49fb74, DP_FRAME=0x511dc4,
    DP_FACE_WIDTH=0x48c988, DP_FACE_HEIGHT=0x48c98c,
    DP_FACE_WIDTH_F=0x48c998, DP_FACE_HEIGHT_F=0x48c99c
};

static inline void dp_viewport(uint32_t width,uint32_t height) {
    fc_set_u32(DP_WIDTH,width);
    fc_set_u32(DP_HEIGHT,height);
    fc_set_u32(DP_FACE_WIDTH,width);
    fc_set_u32(DP_FACE_HEIGHT,height);
    fc_set_u32(DP_FACE_WIDTH_F,fc_dp_fbits((float)(int32_t)width));
    fc_set_u32(DP_FACE_HEIGHT_F,fc_dp_fbits((float)(int32_t)height));
}

void fc_draw_packets(uint32_t head);

#endif
