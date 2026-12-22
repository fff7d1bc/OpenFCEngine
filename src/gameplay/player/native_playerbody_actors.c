#include "native_playerbody_actors.h"

/* Movement and pose consume different fractions of a tick. The stored
   remainders are signed when read, even for an unusual starting state. */
FcPlayerCadence fc_body_cadence(uint32_t delta,uint8_t movement,uint8_t pose) {
    uint32_t move_ticks=delta+(int8_t)movement;
    uint32_t pose_ticks=delta+(int8_t)pose;
    return (FcPlayerCadence){
        (uint32_t)((int32_t)move_ticks>>3),(uint32_t)((int32_t)pose_ticks>>1),
        move_ticks&7,pose_ticks&1
    };
}

uint32_t fc_body_mesh_mask(uint32_t blend,int proxy) {
    /* During a transformation draw both sets of parts. */
    uint32_t mask=1;
    if (blend) mask|=proxy?10:4;
    if (blend!=65536) mask|=proxy?4:2;
    return mask;
}

uint32_t fc_body_glow_level(uint32_t count,uint32_t current,uint32_t phase) {
    /* count and current come from animation bytes. Match the private
       runtime's guarded division if the animation has no frames. */
    return count?((current+phase)%count)*127/count:0;
}

uint32_t fc_body_arrow_height(uint32_t blend) {
    int32_t offset=(int32_t)(0u-358u*blend);
    return 0x27c0u+((uint32_t)(offset>>12)&~15u);
}

uint32_t fc_body_arrow_color(uint32_t intensity) {
    /* Negative overflow follows the same unsigned limit as a bright arrow. */
    uint32_t level=(uint32_t)((int32_t)(intensity<<7)>>16);
    return (level>127?127:level)<<16;
}

uint32_t fc_body_arrow_depth(int16_t first,int16_t second) {
    return (uint32_t)(((int32_t)first+second)/2-256);
}

uint32_t fc_body_beam_end(uint32_t position,uint32_t axis) {
    /* Keep bits 4..27 of this basis component as a signed distance. */
    uint32_t distance=(axis>>4)&0xffffff;
    return position+((distance^0x800000u)-0x800000u);
}
