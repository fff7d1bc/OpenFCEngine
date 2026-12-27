/* A travelling bolt has an origin, a per-tick velocity and two live
   endpoints. The first update initializes both ends without aging it. */
#include "bolt.h"
#include "effect_pass.h"
#include "native_strand.h"
#include "record_pool.h"
#include "rewrite_ribbon_layout.h"
#include "math/native_geometry.h"
#include "platform/records.h"

void fc_emit_bolt(uint32_t span,int16_t width,uint32_t speed,uint32_t colour,
                  const volatile uint32_t start[3],const volatile uint32_t end[3]) {
    uint32_t bolt=fc_take_record(PC_BOLT_POOL);
    if (!bolt) return;
    uint32_t direction[3];
    for (unsigned i=0;i<3;i++) direction[i]=end[i]-start[i];
    uint32_t distance=fc_guidance(direction);
    for (unsigned i=0;i<3;i++) {
        uint32_t component=(uint32_t)(int16_t)(direction[i]>>4);
        fc_set_u16(bolt+52+2*i,fc_shift_signed(span*component,12));
        fc_set_u32(bolt+40+4*i,fc_line_velocity(speed,component));
        fc_set_u32(bolt+4+4*i,start[i]);
    }
    fc_set_u16(bolt+58,0);
    fc_set_u16(bolt+60,fc_line_duration(distance,span,speed));
    fc_set_u16(bolt+62,0x8000);
    fc_set_u32(bolt+64,colour);
    fc_set_u16(bolt+68,fc_shift_signed((uint32_t)width,1));
}

static int advance(uint32_t bolt,uint32_t delta) {
    uint16_t flags=fc_get_u16(bolt+62),age=fc_get_u16(bolt+58);
    if (flags&0x8000) fc_set_u16(bolt+62,flags&0x7fff);
    else {
        age+=delta;
        fc_set_u16(bolt+58,age);
    }
    if (age>=fc_get_u16(bolt+60)) return 0;
    for (unsigned i=0;i<3;i++) {
        uint32_t velocity=fc_get_u32(bolt+40+4*i);
        uint32_t start=fc_get_u32(bolt+4+4*i)+fc_shift_signed(velocity*age,4);
        uint32_t extent=(uint32_t)(int16_t)fc_get_u16(bolt+52+2*i)<<4;
        fc_set_u32(bolt+16+4*i,start);
        fc_set_u32(bolt+28+4*i,start+extent);
    }
    return 1;
}

void fc_update_bolts(uint32_t delta) {
    uint32_t previous=0,bolt=fc_get_u32(PC_BOLT_POOL+PC_RECORD_ACTIVE);
    while (bolt) {
        uint32_t next=fc_get_u32(bolt+PC_RECORD_NEXT);
        if (advance(bolt,delta)) previous=bolt;
        else fc_return_record(PC_BOLT_POOL,previous,bolt);
        bolt=next;
    }
}
