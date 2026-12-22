#include "native_travel.h"
#include "math/native_vector.h"

/* The dead zone tests the unwrapped difference. Only the subsequent
 * shortest turn is cyclic. A half-turn goes in the positive direction. */
FcTravelTurn fc_travel_turn(uint32_t from,uint32_t to,uint32_t elapsed) {
    uint32_t gap=to-from;
    uint32_t wrapped=gap&4095;
    uint32_t distance=gap>>31?0u-gap:gap;
    int32_t limit=(int32_t)fc_shift_signed((3*elapsed)<<9,8);
    int32_t arc=(int32_t)(wrapped>2048?4096-wrapped:wrapped);
    uint32_t step=(uint32_t)(limit<arc?limit:arc);
    return (FcTravelTurn){gap,distance,wrapped>2048?from-step:from+step};
}

uint32_t fc_travel_clip(uint32_t draw) {
    uint32_t choice=58+draw%10;
    return choice==67?68:choice;
}

int fc_travel_clear(uint32_t clip) {
    return (clip>=64 && clip<=66) || clip==68;
}

FcRouteCommand fc_route_command(uint32_t code) {
    if ((code>=1 && code<=7) || (code>=10 && code<=15)) return FC_ROUTE_MODE;
    if (code==19) return FC_ROUTE_HOLD;
    if (code==20 || code==21) return FC_ROUTE_GATE;
    return code==22?FC_ROUTE_SPEED:FC_ROUTE_SKIP;
}

uint32_t fc_route_rate(uint32_t value) {
    return (value*41*256)/300;
}

/* Very close pairs count as aligned, even across a facing change.
 * The sample preserves the sign-specific intermediate results for
 * callers resuming at the shared projection test. */
FcFollowAlignment fc_follow_alignment(uint32_t dot,uint32_t length) {
    if ((int32_t)length<16) return (FcFollowAlignment){65536,0,0,0};
    uint32_t reciprocal=0x80000000u/(length/2);
    int forward=(int32_t)dot>0;
    uint32_t magnitude=forward?dot:0u-dot;
    uint32_t value=fc_fixed_product(reciprocal,magnitude);
    return (FcFollowAlignment){forward?value:0u-value,reciprocal,magnitude,value};
}

uint32_t fc_capture_radius(uint32_t trigger,uint32_t reach) {
    return ((trigger+1024)<<4)+reach;
}

uint32_t fc_capture_side(uint32_t first_team,uint32_t entrant) {
    return first_team==entrant?1:2;
}

/* Rates are signed fixed-point. Multiply in 32 bits and round toward
 * zero on the sixteenth. Keep the low carry adjustment for the caller. */
FcDriveStep fc_drive_step(uint32_t rate,uint32_t elapsed) {
    uint32_t product=rate*elapsed;
    return (FcDriveStep){(uint32_t)((int32_t)product/16),product>>31?15:0};
}

/* Apply one permitted change before computing distance. The signed
   comparison follows the wrapping addition or subtraction. Only
   braking clamps a negative result to zero. */
uint32_t fc_drive_adjust(FcDriveSpeed speed,uint32_t step) {
    uint32_t actual=(uint32_t)speed.actual;
    if (speed.actual<speed.target) {
        actual+=step;
        if ((int32_t)actual>speed.target) actual=(uint32_t)speed.target;
    } else if (speed.actual>speed.target) {
        actual-=step;
        if ((int32_t)actual<speed.target) actual=(uint32_t)speed.target;
        if ((int32_t)actual<0) actual=0;
    }
    return actual;
}

uint32_t fc_drive_pitch(uint32_t angle) {
    return angle>1000 && angle<3072?1000:angle;
}

/* For a 12-bit yaw gap, the speed reduction uses the shorter arc up to
   a quarter turn. The PC folds at 2028. From 2029 through 2048 both
   arcs exceed the 1024 cap, so folding early gives the same result. */
uint32_t fc_drive_limit(uint32_t difference) {
    uint32_t turn=difference>2028?4096-difference:difference;
    return turn>1024?1024:turn;
}

uint32_t fc_drive_corner_factor(uint32_t turn,uint32_t limit) {
    return 65536-fc_shift_signed(turn*limit,6);
}

uint32_t fc_drive_fraction(uint32_t length,uint32_t progress) {
    uint32_t divisor=fc_shift_signed(length,1);
    return fc_fixed_product(divisor?0x80000000u/divisor:0,progress);
}
