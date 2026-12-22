/* Fixed point policy for the airborne controller. This distance is
 * distinct from the ordinary navigation approximation. Ties keep the
 * first eligible pickup in list order. */
#include "native_flight.h"
#include "sky_captain_mode.h"
#include "math/native_vector.h"

FcFlightRange fc_flight_range(uint32_t dx,uint32_t dz) {
    uint32_t x=dx>>31?0u-dx:dx,z=dz>>31?0u-dz:dz;
    uint32_t small=(int32_t)z<(int32_t)x?z:x;
    uint32_t sign=0u-(small>>31);
    uint32_t half=fc_shift_signed(small-sign,1);
    return (FcFlightRange){x+(z-half),z-half,sign,half};
}

uint32_t fc_flight_speed(uint32_t source) {
    return (uint32_t)((int32_t)(source<<12)/300);
}

uint32_t fc_flight_interval(uint32_t source) {
    return fc_shift_signed(source*300,8);
}

/* The high start adds to the nominal altitude even when both bits
   are set. Only the grounded start switches movement to rising. */
enum FcFlightAltitude fc_flight_spawn_altitude(uint8_t options) {
    if (options&FC_FLIGHT_SPAWN_HIGH) return FC_FLIGHT_ABOVE_HEIGHT;
    if (options&FC_FLIGHT_SPAWN_GROUNDED) return FC_FLIGHT_ON_FLOOR;
    return FC_FLIGHT_AT_HEIGHT;
}

uint32_t fc_flight_reciprocal(uint32_t span) {
    uint32_t denominator=fc_shift_signed(span<<4,1);
    return denominator?0x80000000u/denominator:0;
}

uint32_t fc_flight_offset(uint32_t draw,uint32_t radius) {
    return fc_shift_signed(((draw&2047)-1024)*radius,3);
}

/* Steering can change even if the pickup loses to home. In that case
   keep the previous goal. Only an empty search redirects to home. */
FcFlightApproach fc_flight_approach(uint32_t home,bool found,uint32_t pickup) {
    int32_t distance=(int32_t)(found ? pickup : home);
    FcFlightRecovery action;
    if (!found) action=FC_FLIGHT_GO_HOME;
    else if (distance<0x1000) action=FC_FLIGHT_HEAL;
    else if (distance<(int32_t)home) action=FC_FLIGHT_SEEK_PICKUP;
    else action=FC_FLIGHT_KEEP_GOAL;
    return (FcFlightApproach){action,distance<0x14000};
}

uint32_t fc_flight_boost(uint32_t difficulty) {
    return 4-fc_shift_signed(difficulty,2);
}

uint32_t fc_flight_cooldown(uint32_t difficulty) {
    return 848-FC_FLIGHT_DIFFICULTY_STEP*difficulty;
}

FcFlightReload fc_flight_reload(uint32_t base,uint8_t mode,uint32_t draw) {
    if (mode==FC_SKY_DEFEND) {
        uint32_t jitter=draw&31;
        return (FcFlightReload){jitter,base-jitter};
    }
    uint32_t jitter=draw&255;
    return (FcFlightReload){jitter,base+jitter};
}
