#ifndef FC_SOFTWARE_PACKET_STORE_H
#define FC_SOFTWARE_PACKET_STORE_H

#include "platform/records.h"
#include "native_drawpacket.h"
#include "rendering/rewrite_draw_layout.h"

enum {
    DP_BUCKETS=0x499ad0, DP_COUNT=0x499af4, DP_RECIP=0x499b08,
    DP_ROTATION=0x499b24, DP_UV_SCALE=0x4845f0, DP_MULTIPLY=0x48da20,
    DP_WIDTH=0x49fb70, DP_HEIGHT=0x49fb74, DP_SCALE=0x511e58, DP_WIDE=0x511ee0,
    DP_FRAME=0x511dc4, DP_PIXELS=0x511f64, DP_PITCH=0x511f98,
    DP_VIEW=0x511d20, DP_SPLIT=0x511f54, DP_PLAYERS=0x511f50, DP_ROLE=0x511fa0,
    DP_DESATURATE=0x511f78
};

static inline void dp_viewport(uint32_t width,uint32_t height) {
    fc_set_u32(DP_WIDTH,width);
    fc_set_u32(DP_HEIGHT,height);
    fc_set_u32(0x48c988,width);
    fc_set_u32(0x48c98c,height);
    fc_set_u32(0x48c998,fc_dp_fbits((float)(int32_t)width));
    fc_set_u32(0x48c99c,fc_dp_fbits((float)(int32_t)height));
}

void fc_draw_packets(uint32_t head);

#endif
