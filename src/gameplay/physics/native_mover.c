/* Fixed point surface responses. The first turn compares a signed
 * heading before wrapping. Class three deliberately targets -1. */
#include "native_mover.h"
#include "math/native_vector.h"

uint32_t fc_surface_target(int32_t angle,unsigned code) {
    switch (code) {
    case 1:return angle<1024?0:angle<=3072?2048:4096;
    case 2:return angle<2048?1024:3072;
    case 3:return angle<512?UINT32_MAX:angle<=2560?1536:3584;
    case 4:return angle<1536?512:angle<=3584?2560:4096;
    default:return 0;
    }
}

uint32_t fc_surface_turn(uint32_t target,int32_t heading) {
    int32_t delta=(int32_t)(target-(uint32_t)heading);
    return (uint32_t)(delta>8?8:delta< -8?-8:delta);
}

FcImpact fc_impact_scale(uint32_t speed) {
    uint32_t limited=speed>0x300000?0x300000:speed;
    uint32_t n=limited>0x93333?(limited-0x93333)*512:0;
    return (FcImpact){n,n/0x2cccd*128};
}

/* The policies divide by 100, 125 or 150. The shifted product and
 * its rounding correction are both observable in the PC caller. */
FcImpactQuotient fc_impact_quotient(uint32_t units,unsigned policy) {
    static const int32_t reciprocal[]={0x51eb851f,0x10624dd3,0x1b4e81b5};
    static const uint8_t shift[]={5,3,4};
    int64_t product=(int64_t)(int32_t)units*reciprocal[policy];
    uint32_t upper=(uint32_t)((uint64_t)product>>32);
    uint32_t base=fc_shift_signed(upper,shift[policy]);
    return (FcImpactQuotient){base,base>>31,upper};
}

/* Entries are indexed by the map's tag minus 32. Axis 0 is X, 1 is Z. */
FcDisplacement fc_surface_displacement(unsigned index) {
    static const FcDisplacement directions[]={
        {1,512},{1,1024},{1,-512},{1,-1024},
        {0,512},{0,1024},{0,-512},{0,-1024},
        {1,146},{1,-146},{0,146},{0,-146},
        {1,292},{1,-292},{0,292},{0,-292}
    };
    return directions[index];
}

uint32_t fc_surface_amount(int32_t amount) {
    return amount<0?10000:(uint32_t)amount;
}
