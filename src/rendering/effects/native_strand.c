/* Travelling line effects use signed 12-bit directions and 16-bit
 * screen coordinates. Keep the two stages of fixed-point rounding. */
#include "native_strand.h"
#include "math/native_vector.h"

static uint32_t line_ratio(uint32_t value,uint32_t divisor) {
    return divisor?(uint32_t)((int64_t)(int32_t)value/(int32_t)divisor):value;
}

uint32_t fc_line_duration(uint32_t distance,uint32_t span,uint32_t speed) {
    uint32_t travel=fc_shift_signed(distance,4)-span;
    if ((int32_t)travel<0) return 0;
    return line_ratio(travel*300,fc_shift_signed(speed,4));
}

uint32_t fc_line_velocity(uint32_t speed,uint32_t component) {
    uint32_t per_tick=(uint32_t)((int32_t)speed/300);
    return fc_shift_signed(per_tick*component,8);
}

FcLineGeometry fc_line_geometry(uint32_t start,uint32_t end,int16_t near_z,int16_t far_z,
                                int16_t thickness) {
    uint32_t x=(int16_t)start-(int16_t)end;
    uint32_t y=(int16_t)(end>>16)-(int16_t)(start>>16);
    uint32_t mx=(uint32_t)(int16_t)start+fc_shift_signed(0-x,1);
    uint32_t my=(uint32_t)(int16_t)(start>>16)+fc_shift_signed(y,1);
    uint32_t width=line_ratio(fc_shift_signed((uint32_t)thickness,1)<<10,(uint32_t)near_z);
    if ((int32_t)width<3) width=3;
    uint32_t depth=fc_shift_signed((uint32_t)(near_z+far_z),1)-200;
    FcApproximation span=fc_distance2(x,y);
    uint32_t factor=line_ratio(width<<10,span.major+span.correction);
    return (FcLineGeometry){(mx&65535)|(my<<16),depth,width,
                            fc_shift_signed(factor*x,10),fc_shift_signed(factor*y,10)};
}

uint32_t fc_strand_decrement(uint16_t rate,uint32_t elapsed) {
    return fc_shift_signed(rate*elapsed,8);
}

uint32_t fc_strand_channel(uint32_t color,uint32_t decrement) {
    return (int32_t)decrement>(int32_t)color?0:(color-decrement)&255;
}

/* Only the transition from one to zero ends periodic regeneration.
   Later rows can still generate with a zero or negative count. */
FcStrandRepeat fc_strand_repeat(uint16_t flags,int8_t count) {
    if (count<=0) return (FcStrandRepeat){flags,(uint8_t)count,false,true};
    --count;
    if (!count) flags=(flags&~FC_STRAND_PERIODIC)|FC_STRAND_RETIRE_WHEN_EMPTY;
    return (FcStrandRepeat){flags,(uint8_t)count,true,count!=0};
}

uint32_t fc_strand_motion(uint32_t delta,uint32_t elapsed) {
    return fc_shift_signed(delta*elapsed,3);
}

uint32_t fc_strand_width_step(int16_t from,int16_t to,uint32_t points) {
    return line_ratio((uint32_t)(to-from)<<4,points);
}

uint32_t fc_strand_projected_width(uint32_t width,int16_t depth) {
    uint32_t pixels=line_ratio(fc_shift_signed(width,4)<<12,(uint32_t)depth);
    return (int32_t)pixels<3?3:pixels;
}

/* The point at a joint is shared by the two neighboring segments.
 * Use the perpendicular to the chord across both of them. A zero
 * chord takes the thin-line path, even with a nonzero width. */
FcStrandOffset fc_strand_offset(int16_t x,int16_t y,uint32_t width) {
    FcApproximation d=fc_distance2((uint32_t)x,(uint32_t)y);
    uint32_t span=d.major+d.correction;
    uint32_t factor=span?line_ratio(width<<10,span):0;
    return (FcStrandOffset){fc_shift_signed(factor*(uint32_t)x,10),
                            fc_shift_signed(factor*(uint32_t)y,10),span};
}
