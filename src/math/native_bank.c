#include "native_bank.h"
#include "native_integer.h"

static uint32_t blend(uint32_t previous,uint32_t request) {
    /* Wrap before dividing by four. A negative fraction rounds down. */
    return fc_asr32(3u*previous+request,2);
}

void fc_smooth_vector_history(const volatile uint32_t request[3],volatile uint32_t history[3]) {
    uint32_t x=history[0];
    history[0]=blend(x,request[0]);
    /* Save the previous Z before writing Y, then read the live request.
       With a one-word overlap the Y write can change the Z request. */
    uint32_t y=history[1];
    uint32_t next_y=request[1];
    uint32_t z=history[2];
    history[1]=blend(y,next_y);
    history[2]=blend(z,request[2]);
}
