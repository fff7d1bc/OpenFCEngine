#include "glow.h"
#include "native_modelsvc.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/wide.h"
#include "platform/records.h"
#include "math/rewrite_angles.h"
#include <string.h>

static FcGlowPoint ray(uint32_t angle,uint32_t radius) {
    uint32_t sine,cosine;
    fc_sincos(angle,pc_quarter_wave(),&sine,&cosine);
    return (FcGlowPoint){fc_asr32(cosine*radius,16),fc_asr32(sine*radius,16)};
}

static void vertex(uint32_t packet,unsigned index,FcGlowPoint point) {
    fc_set_u16(fc_draw_x(packet,index),point.x);
    fc_set_u16(fc_draw_y(packet,index),point.y);
}

void fc_draw_glow(enum FcGlowStyle style,const void *projected,
                  uint32_t primary,uint32_t secondary,uint32_t cap,
                  uint32_t size,uint32_t bias,uint32_t phase) {
    int star=style==FC_GLOW_STAR;
    /* The additional view must have room for the entire fan. */
    if (!star && fc_wide_running() && !fc_wide_fan_room(cap)) return;

    int16_t xyz[3];
    memcpy(xyz,projected,sizeof xyz);
    uint32_t depth=(uint32_t)xyz[2]-bias;
    if ((int32_t)depth<=0) return;
    FcGlowPoint center={(uint32_t)xyz[0],(uint32_t)xyz[1]};
    uint32_t radius=xyz[2]?(uint32_t)((int64_t)(int32_t)(size<<12)/xyz[2]):0;
    uint32_t count=fc_glow_samples(radius,cap,star);
    uint32_t fill=(star?secondary:primary)&~255u,edge=star?primary:secondary;
    uint32_t base=fc_get_u32(FC_DRAW_CURSOR);
    /* Even a zero cap reserves the initial command in the original view. */
    uint32_t reserved=(int32_t)count>0?count:1;
    for (uint32_t i=0;i<reserved;i++) {
        uint32_t packet=base+i*FC_DRAW_PACKET_BYTES;
        fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
        fc_set_u32(packet,depth);
        fc_set_u8(packet+FC_DRAW_COMMAND,0x5b);
        fc_set_u8(packet+FC_DRAW_BLEND,2);
        if (!star) vertex(packet,0,center);
        fc_set_u32(fc_draw_colour(packet,0),fill);
        fc_set_u32(fc_draw_colour(packet,1),edge);
        fc_set_u32(fc_draw_colour(packet,2),edge);
        fc_set_u8(packet+FC_DRAW_FORMAT,7);
    }
    if ((int32_t)count<4) return;

    /* Mirror one quarter-turn into four packet runs. Keep the individual
       offsets because a producer can cap the count between multiples of four. */
    uint32_t step=0x20000u/count,angle=fc_asr32(phase,8),shift=phase&255;
    uint32_t position=star?step:(shift+1)*step+16;
    FcGlowPoint previous=star?(FcGlowPoint){0,0}:ray(angle,radius);
    for (uint32_t i=0;i<count/4;i++,position+=step) {
        FcGlowPoint next=ray(angle+(uint32_t)((int32_t)position/32),radius);
        for (unsigned q=0;q<4;q++) {
            uint32_t packet=base+(q*count/4+i)*FC_DRAW_PACKET_BYTES;
            if (star) {
                FcGlowStar corners=fc_glow_star(center,next,shift,q);
                vertex(packet,0,corners.outer);
                vertex(packet,1,corners.left);
                vertex(packet,2,corners.right);
            } else {
                vertex(packet,1,fc_glow_quadrant(center,previous,q));
                vertex(packet,2,fc_glow_quadrant(center,next,q));
            }
        }
        previous=next;
    }
}
