#ifndef FC_MUZZLE_POLICY_H
#define FC_MUZZLE_POLICY_H
/* Muzzle appearance only. Frame selection and geometry are shared by all policies. */
#include "rendering/models/player_draw.h"
#include "rendering/view/rewrite_view_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include <stdint.h>
#include "rendering/rewrite_draw_layout.h"
#ifndef FC_MUZZLE_POLICY
#define FC_MUZZLE_POLICY 1
#endif
#if FC_MUZZLE_POLICY < 0 || FC_MUZZLE_POLICY > 2
#error FC_MUZZLE_POLICY must be 0 (original), 1 (restored), or 2 (restored half gain)
#endif
#ifndef FC_MUZZLE_DIAGNOSTICS
#define FC_MUZZLE_DIAGNOSTICS 0
#endif

static inline int fc_muzzle_target(uint32_t descriptor) {
    return descriptor==PC_FLASH_STYLE && fc_get_u32(descriptor+0x18)==3 &&
        fc_get_u32(descriptor+0x14)==9;
}
static inline int fc_muzzle_original_corner(uint32_t packet) {
    for(unsigned i=0;i<4;i++)
        if((int16_t)fc_get_u16(packet+0x28+4*i)<640 &&
           (int16_t)fc_get_u16(packet+0x2a+4*i)<480) return 1;
    return 0;
}
static inline int fc_muzzle_viewport(uint32_t packet) {
    int lo_x=32767,hi_x=-32768,lo_y=32767,hi_y=-32768;
    for(unsigned i=0;i<4;i++) {
        int x=(int16_t)fc_get_u16(packet+0x28+4*i),y=(int16_t)fc_get_u16(packet+0x2a+4*i);
        if(x<lo_x)lo_x=x;
        if(x>hi_x)hi_x=x;
        if(y<lo_y)lo_y=y;
        if(y>hi_y)hi_y=y;
    }
    /* Projection uses quarter pixels. The selected renderer clips the polygon. */
    return hi_x>=0 && lo_x<(fc_get_u8(PC_SPLIT)?1280:2560) && hi_y>=0 && lo_y<1920;
}
static inline uint32_t fc_muzzle_half_rgb(uint32_t word) {
    /* Integer channels round down:127 becomes63. This is nominal half input;
     * final RGB565/intensity-table quantization is not exact half pixel light. */
    return ((word>>1)&0x7f7f7f00u)|(word&255u);
}
static inline void fc_muzzle_gain(uint32_t packet,uint32_t descriptor) {
#if FC_MUZZLE_POLICY == 2
    if(fc_muzzle_target(descriptor))
        for(unsigned i=0;i<4;i++) {
            uint32_t at=packet+0x18+4*i;
            fc_set_u32(at,fc_muzzle_half_rgb(fc_get_u32(at)));
        }
#else
    (void)packet;(void)descriptor;
#endif
}

#if FC_MUZZLE_DIAGNOSTICS
#include <stdio.h>
#include "math/native_rng.h"
static unsigned fc_muzzle_diagnostic_serial;
static inline uint32_t fc_muzzle_rng_digest(void) {
    const FcRandomState *state=fc_random_state();
    uint32_t h=state->stream[1].cursor;
    for(unsigned i=0;i<FC_RING_WORDS;i++)h=(h^state->stream[0].word[i])*16777619u;
    return h;
}
static inline unsigned fc_muzzle_begin(const uint32_t start[3],const uint32_t end[3],uint32_t descriptor) {
    if(!fc_muzzle_target(descriptor) || fc_muzzle_diagnostic_serial>=32) return 0;
    unsigned serial=++fc_muzzle_diagnostic_serial;
    uint32_t camera=fc_get_u32(PC_VIEW);
    fprintf(stderr,"muzzle begin serial=%u policy=%u phase=%u clock=%u split=%u arena=%x uv=%08x rgb=%08x,%08x width=%u,%u start=%d,%d,%d end=%d,%d,%d camera=%d,%d,%d rng=%08x\n",
        serial,FC_MUZZLE_POLICY,fc_get_u32(PC_PHASE),fc_get_u32(PC_MISSION_CLOCK),fc_get_u8(PC_SPLIT),fc_get_u32(FC_DRAW_CURSOR),
        fc_get_u32(descriptor+0x10),fc_get_u32(descriptor),fc_get_u32(descriptor+4),fc_get_u32(descriptor+8),fc_get_u32(descriptor+12),
        (int32_t)start[0],(int32_t)start[1],(int32_t)start[2],
        (int32_t)end[0],(int32_t)end[1],(int32_t)end[2],
        camera?(int32_t)fc_get_u32(camera+PC_VIEW_EYE):0,camera?(int32_t)fc_get_u32(camera+PC_VIEW_EYE+4):0,camera?(int32_t)fc_get_u32(camera+PC_VIEW_EYE+8):0,
        fc_muzzle_rng_digest());
    return serial;
}
static inline void fc_muzzle_corners(unsigned serial,uint32_t packet) {
    if(!serial)return;
    fprintf(stderr,"muzzle corners serial=%u packet=%x original=%d viewport=%d xy=%d,%d;%d,%d;%d,%d;%d,%d\n",
        serial,packet,fc_muzzle_original_corner(packet),fc_muzzle_viewport(packet),
        (int16_t)fc_get_u16(packet+0x28),(int16_t)fc_get_u16(packet+0x2a),
        (int16_t)fc_get_u16(packet+0x2c),(int16_t)fc_get_u16(packet+0x2e),
        (int16_t)fc_get_u16(packet+0x30),(int16_t)fc_get_u16(packet+0x32),
        (int16_t)fc_get_u16(packet+0x34),(int16_t)fc_get_u16(packet+0x36));
}
static inline void fc_muzzle_end(unsigned serial,uint32_t base) {
    if(!serial)return;
    uint32_t end=fc_get_u32(FC_DRAW_CURSOR),bytes=end-base;
    fprintf(stderr,"muzzle end serial=%u bytes=%u uv=%08x source_rgb=%08x,%08x rng=%08x",
        serial,bytes,fc_get_u32(PC_FLASH_UV),fc_get_u32(PC_FLASH_STYLE),fc_get_u32(PC_FLASH_STYLE+4),fc_muzzle_rng_digest());
    if(bytes==FC_DRAW_PACKET_BYTES)fprintf(stderr," packet_rgb=%08x,%08x,%08x,%08x flags=%02x class=%u bank=%u",
        fc_get_u32(base+0x18),fc_get_u32(base+0x1c),fc_get_u32(base+0x20),fc_get_u32(base+0x24),
        fc_get_u8(base+4),fc_get_u8(base+6),fc_get_u8(base+7));
    fputc('\n',stderr);
}
#endif
#endif
