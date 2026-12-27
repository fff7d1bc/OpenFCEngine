#include "native_playerbody.h"
#include "gameplay/combat/native_health.h"

uint32_t fc_meter_amount(uint32_t current) {
    return (int32_t)current<0?0:current;
}

FcMeter fc_meter_create(uint32_t current,uint32_t maximum) {
    /* The meter spans 96 display units in 16.16. A zero maximum gives
       a zero scale. The threshold uses signed division. */
    int32_t limit=(int32_t)maximum;
    int32_t amount=(int32_t)fc_meter_amount(current);
    int32_t threshold=limit/3;
    FcMeter meter={(uint32_t)amount,limit?(uint32_t)((96<<16)/limit):0,
                   (uint32_t)threshold,fc_initial_band(amount,threshold)};
    return meter;
}
