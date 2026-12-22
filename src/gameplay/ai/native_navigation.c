#include "native_navigation.h"
#include "math/native_integer.h"
#include "math/native_vector.h"

FcRouteRatio fc_route_fraction(uint32_t distance,uint32_t length) {
    uint32_t divisor=fc_magnitude32(length)>>1;
    uint32_t factor=divisor?0x80000000u/divisor:0;
    uint32_t amount=fc_fixed_product(factor,fc_magnitude32(distance));
    if (((int32_t)distance>0) != ((int32_t)length>0)) amount=0u-amount;
    return (FcRouteRatio){factor,amount};
}

uint32_t fc_route_gap(uint32_t extent,uint32_t distance) { return extent-fc_magnitude32(distance); }

uint32_t fc_route_heading(uint32_t angle,uint32_t scale,uint32_t position) {
    uint32_t slope=fc_shift_signed((scale<<2)*angle,9);
    return fc_shift_signed(slope*position,16);
}

uint32_t fc_route_weight(uint32_t gap,uint32_t scale) {
    uint32_t influence=fc_shift_signed(fc_fixed_product(gap,scale<<10),2);
    return fc_shift_signed(influence*influence,12);
}

uint32_t fc_route_ascent(uint32_t length,uint32_t progress) {
    uint32_t divisor=length<<7;
    return fc_fixed_product(divisor?0x80000000u/divisor:0,progress);
}

FcRouteExits fc_route_exits(uint32_t packed,uint32_t tail) {
    return (FcRouteExits){{packed>>22,(packed>>12)&1023,(packed>>2)&1023,tail>>6}};
}

unsigned fc_route_policy(unsigned mode) {
    if (!mode) return FC_ROUTE_RANDOM_SCORE;
    if (mode<=5) return FC_ROUTE_TOWARD_ACTOR;
    if (mode==6) return FC_ROUTE_TOWARD_NODE;
    if (mode>=9 && mode<=13) return FC_ROUTE_AWAY_FROM_ACTOR;
    if (mode==14) return FC_ROUTE_TOWARD_NODE_14;
    return FC_ROUTE_SKIP_SCORE;
}

uint32_t fc_route_projection(uint32_t x,uint32_t z,uint32_t dx,uint32_t dz,uint32_t mode) {
    uint32_t dot=x*dx+z*dz;
    /* Only actor targets reverse direction. Mode 14 keeps mode 6's sign. */
    return fc_route_policy(mode)==FC_ROUTE_AWAY_FROM_ACTOR?0u-dot:dot;
}

uint32_t fc_route_load(uint32_t score,uint32_t traffic) {
    /* Each occupant halves a positive score, discarding the low bit. */
    return (int32_t)score>0?score>>(traffic&15):score;
}

/* The PC norm changes both components near a diagonal. Keep the
 * intermediate terms used by the following angle helper as well. */
FcRouteFlat fc_route_flat(uint32_t x,uint32_t z,uint32_t scratch) {
    uint32_t large=fc_magnitude32(x),small=fc_magnitude32(z);
    if ((int32_t)large<(int32_t)small) {
        uint32_t swap=large;
        large=small;
        small=swap;
    }
    if ((int32_t)small>(int32_t)fc_shift_signed(large,1)) scratch=53*small;
    FcApproximation flat=fc_distance2(x,z);
    return (FcRouteFlat){flat.minor,flat.major,flat.major+flat.correction,scratch};
}

uint32_t fc_route_speed(uint32_t speed) {
    return (uint32_t)((int32_t)(speed<<8)/300);
}

/* Limit the turn to the remaining straight and half of either
 * segment. Halves truncate toward zero, including downhill edges. */
uint32_t fc_route_turn(int32_t current,int32_t progress,int32_t next) {
    int32_t extent=current/2;
    int32_t left=(int32_t)((uint32_t)current-(uint32_t)progress);
    if (left<extent) extent=left;
    if (next/2<extent) extent=next/2;
    return extent>0?(uint32_t)extent:0;
}

FcRouteYaw fc_route_yaw(int16_t from,int16_t to) {
    int32_t difference=(int32_t)to-from;
    uint32_t gap=(uint32_t)difference&4095;
    /* Either exact half-turn steers in the positive direction. */
    int32_t change=gap>2048?(int32_t)gap-4096:(int32_t)gap;
    return (FcRouteYaw){difference,gap,(int16_t)change};
}

uint32_t fc_route_bank(int32_t difference) {
    if (difference>2048) difference-=4096;
    else if (difference< -2048) difference+=4096;
    if (difference< -2048) difference=-2048;
    if (difference>2048) difference=2048;
    return (uint32_t)(-3*difference/8);
}
