#ifndef FC_NATIVE_DIALOGSVC_H
#define FC_NATIVE_DIALOGSVC_H
#include <stdint.h>

static inline uint32_t dialogsvc_low(uint32_t value,uint32_t part) {
    return (value&~255u)|(uint8_t)part;
}

/* Subtract modulo 2^32 before interpreting the extent as signed. Both
   positive and negative halves truncate toward zero, including INT_MIN. */
static inline uint32_t dialogsvc_half(uint32_t delta) {
    return delta>>31 ? 0u-((0u-delta)/2u) : delta/2u;
}
static inline uint32_t dialogsvc_offset(uint32_t left,uint32_t right,uint32_t size) {
    return dialogsvc_half(right-left)-dialogsvc_half(size);
}
static inline uint32_t dialogsvc_command(uint32_t word) {
    return (word&65535u)-0x471u;
}
#endif
