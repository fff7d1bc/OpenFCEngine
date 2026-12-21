#ifndef FC_NATIVE_LOCALSVC_H
#define FC_NATIVE_LOCALSVC_H
#include <stdint.h>

static inline uint32_t localsvc_low(uint32_t value,uint32_t part) {
    return (value&~255u)|(uint8_t)part;
}
static inline unsigned localsvc_ready(uint32_t role) {
    return (role&0x80000010u)==16;
}
static inline unsigned localsvc_clear_mask(uint32_t selected) {
    /* Clearing a selection also releases the setup latch. */
    return (uint8_t)~(selected|4);
}

typedef struct {
    uint32_t scaled,reciprocal_hi,ticks;
} LocalSessionClock;
static inline LocalSessionClock localsvc_clock(uint32_t milliseconds) {
    /* Scale within the original 32-bit domain before dividing. Preserve
       the reciprocal product used for EDX and the carry out of bit 5. */
    uint32_t scaled=60u*milliseconds;
    uint32_t high=(uint32_t)(((uint64_t)scaled*0x10624dd3u)>>32);
    return (LocalSessionClock){scaled,high,high>>6};
}

static inline unsigned localsvc_receivable(uint32_t bytes,uint32_t sender) {
    return bytes>=4 && !sender;
}
static inline unsigned localsvc_is_retry(uint32_t result) {
    return result==0x8877001e;
}
#endif
