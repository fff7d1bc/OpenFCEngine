#include "native_areasvc.h"
#include "math/native_integer.h"

/* Elapsed units are 300 Hz ticks. Zero remains live. Only a transition
   to a negative wrapped word issues the timeout, once. */
FcAreaDeadline fc_area_deadline(uint32_t remaining,uint32_t elapsed) {
    if (!fc_area_timed(remaining)) return (FcAreaDeadline){remaining,0,0};
    remaining-=elapsed;
    return (FcAreaDeadline){remaining,1,!fc_area_timed(remaining)};
}

FcPointHit fc_point_after_hit(uint8_t flags) {
    int write=(flags&FC_POINT_STOP_AFTER_HIT)!=0;
    if (write) flags|=FC_AREA_SKIP_CONTACT;
    return (FcPointHit){flags,write};
}

/* Count wall contacts, independent of elapsed time. The signed test is
   after the byte decrement. The caller resets only after issuing. */
FcChainWall fc_chain_wall(uint8_t previous) {
    uint8_t remaining=previous-1;
    return (FcChainWall){remaining,(int8_t)remaining<0};
}

int fc_point_in_range(uint32_t distance) {
    return (int32_t)distance<2*65536;
}

/* A radius has 12 fractional bits. Wrap its square to 32 bits before
   the signed shift to 16.16, including when two radii are combined. */
uint32_t fc_area_radius_squared(uint32_t radius) {
    return fc_asr32(radius*radius,8);
}

/* Point flow truncates before scaling, then wraps and truncates again.
   The following basis call observes the final bit shifted out. */
FcAreaProjection fc_area_project(uint32_t dot,uint32_t scale) {
    uint32_t product=fc_asr32(dot,4)*scale;
    return (FcAreaProjection){fc_asr32(product,12),(product>>11)&1};
}

uint32_t fc_area_velocity(uint32_t radius,uint32_t goal,uint32_t velocity,uint32_t elapsed) {
    uint32_t force=(goal-radius)*2u-8u*(uint32_t)(int16_t)velocity;
    return velocity+(uint32_t)((int32_t)(force*elapsed)>>8);
}

uint32_t fc_area_dot_term(uint32_t a,uint32_t b) {
    return fc_asr32(a*b,12);
}

/* Convert the world delta from 16 to 12 fractional bits before squaring.
   The reach is r*r + a(2r+a), with the two terms rounded down separately.
   Squaring r+a in one step would change which contacts count at the edge. */
FcPulseRange fc_pulse_range(uint32_t dx,uint32_t dy,uint32_t dz,
                            uint32_t actor_radius,uint32_t diameter,uint32_t radius_squared) {
    uint32_t x=fc_asr32(dx,4),y=fc_asr32(dy,4),z=fc_asr32(dz,4);
    uint32_t xy=fc_area_dot_term(x,x)+fc_area_dot_term(y,y);
    uint32_t reach=radius_squared+fc_area_dot_term(diameter+actor_radius,actor_radius);
    return (FcPulseRange){xy,z,xy+fc_area_dot_term(z,z),reach};
}
