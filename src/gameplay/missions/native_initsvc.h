#ifndef FC_NATIVE_INITSVC_H
#define FC_NATIVE_INITSVC_H
#include <stdint.h>
unsigned fc_first_set(uint32_t bits);
typedef struct {
    uint32_t scale, high, product;
} FcRadiusResponse;
FcRadiusResponse fc_radius_response(uint32_t radius,uint32_t distance,int16_t factor);
#endif
