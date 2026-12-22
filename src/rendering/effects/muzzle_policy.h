#ifndef FC_MUZZLE_POLICY_H
#define FC_MUZZLE_POLICY_H
/* PC presentation policy. Source colors, UV selection,
 * RNG and geometry remain owned by the original caller/leaf. */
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
    /* Only 00448010 passes this descriptor in the authenticated translation.
     * Flags3 select its single textured quad; other styles stay original. */
    return descriptor==0x0048c520u && MEM32(descriptor+0x18)==3 &&
        MEM32(descriptor+0x14)==9;
}
static inline int fc_muzzle_original_corner(uint32_t packet) {
    for(unsigned i=0;i<4;i++)
        if((int16_t)MEM16(packet+0x28+4*i)<640 &&
           (int16_t)MEM16(packet+0x2a+4*i)<480) return 1;
    return 0;
}
static inline int fc_muzzle_viewport(uint32_t packet) {
    int lo_x=32767,hi_x=-32768,lo_y=32767,hi_y=-32768;
    for(unsigned i=0;i<4;i++) {
        int x=(int16_t)MEM16(packet+0x28+4*i),y=(int16_t)MEM16(packet+0x2a+4*i);
        if(x<lo_x)lo_x=x;
        if(x>hi_x)hi_x=x;
        if(y<lo_y)lo_y=y;
        if(y>hi_y)hi_y=y;
    }
    /* 00457340 centerX=1280 (split640), centerY=960. The existing
     * software/hardware consumers own actual viewport polygon clipping. */
    return hi_x>=0 && lo_x<(MEM8(0x511f54)?1280:2560) && hi_y>=0 && lo_y<1920;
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
            MEM32(at)=fc_muzzle_half_rgb(MEM32(at));
        }
#else
    (void)packet;(void)descriptor;
#endif
}

#if FC_MUZZLE_DIAGNOSTICS
#include <stdio.h>
static unsigned fc_muzzle_diagnostic_serial;
static inline uint32_t fc_muzzle_rng_digest(void) {
    uint32_t h=MEM32(0x50e36c);
    for(unsigned i=0;i<20;i++)h=(h^MEM32(0x4a2b08+4*i))*16777619u;
    return h;
}
static inline unsigned fc_muzzle_begin(uint32_t start,uint32_t end,uint32_t descriptor) {
    if(!fc_muzzle_target(descriptor) || fc_muzzle_diagnostic_serial>=32) return 0;
    unsigned serial=++fc_muzzle_diagnostic_serial;
    uint32_t camera=MEM32(0x511f48);
    fprintf(stderr,"muzzle begin serial=%u policy=%u phase=%u clock=%u split=%u arena=%x uv=%08x rgb=%08x,%08x width=%u,%u start=%d,%d,%d end=%d,%d,%d camera=%d,%d,%d rng=%08x\n",
        serial,FC_MUZZLE_POLICY,MEM32(0x511fb8),MEM32(0x511ee4),MEM8(0x511f54),MEM32(FC_DRAW_CURSOR),
        MEM32(descriptor+0x10),MEM32(descriptor),MEM32(descriptor+4),MEM32(descriptor+8),MEM32(descriptor+12),
        (int32_t)MEM32(start),(int32_t)MEM32(start+4),(int32_t)MEM32(start+8),
        (int32_t)MEM32(end),(int32_t)MEM32(end+4),(int32_t)MEM32(end+8),
        camera?(int32_t)MEM32(camera+0x7c):0,camera?(int32_t)MEM32(camera+0x80):0,camera?(int32_t)MEM32(camera+0x84):0,
        fc_muzzle_rng_digest());
    return serial;
}
static inline void fc_muzzle_corners(unsigned serial,uint32_t packet) {
    if(!serial)return;
    fprintf(stderr,"muzzle corners serial=%u packet=%x original=%d viewport=%d xy=%d,%d;%d,%d;%d,%d;%d,%d\n",
        serial,packet,fc_muzzle_original_corner(packet),fc_muzzle_viewport(packet),
        (int16_t)MEM16(packet+0x28),(int16_t)MEM16(packet+0x2a),
        (int16_t)MEM16(packet+0x2c),(int16_t)MEM16(packet+0x2e),
        (int16_t)MEM16(packet+0x30),(int16_t)MEM16(packet+0x32),
        (int16_t)MEM16(packet+0x34),(int16_t)MEM16(packet+0x36));
}
static inline void fc_muzzle_end(unsigned serial,uint32_t base) {
    if(!serial)return;
    uint32_t end=MEM32(FC_DRAW_CURSOR),bytes=end-base;
    fprintf(stderr,"muzzle end serial=%u bytes=%u uv=%08x source_rgb=%08x,%08x rng=%08x",
        serial,bytes,MEM32(0x48c530),MEM32(0x48c520),MEM32(0x48c524),fc_muzzle_rng_digest());
    if(bytes==FC_DRAW_PACKET_BYTES)fprintf(stderr," packet_rgb=%08x,%08x,%08x,%08x flags=%02x class=%u bank=%u",
        MEM32(base+0x18),MEM32(base+0x1c),MEM32(base+0x20),MEM32(base+0x24),
        MEM8(base+4),MEM8(base+6),MEM8(base+7));
    fputc('\n',stderr);
}
#endif
#endif
