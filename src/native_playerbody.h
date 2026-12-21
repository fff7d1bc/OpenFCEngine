#ifndef FC_NATIVE_PLAYERBODY_H
#define FC_NATIVE_PLAYERBODY_H
#include <stdint.h>

typedef struct {
    uint32_t current,scale,threshold,state;
} FcMeter;

FcMeter fc_meter_create(uint32_t current,uint32_t maximum);
uint32_t fc_meter_amount(uint32_t current);

#endif
