#include "native_buffer.h"

uint32_t fc_sector_period(uint32_t count,int16_t duration,uint32_t *remainder) {
    int32_t divisor=(int32_t)(count*(uint32_t)duration);
    *remainder=divisor?(uint32_t)(131072%divisor):0;
    return divisor?(uint32_t)(131072/divisor):131072;
}
