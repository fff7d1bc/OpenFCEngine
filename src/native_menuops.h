#ifndef FC_NATIVE_MENUOPS_H
#define FC_NATIVE_MENUOPS_H
#include <stdint.h>

/* Stage selectors are signed bytes, so use guest-width modular arithmetic
   when a row precedes the nominal base. */
static inline uint32_t mo_row_address(uint32_t base,uint32_t selection) {
    return base+24u*(uint32_t)(int8_t)selection;
}
static inline uint32_t mo_low(uint32_t word,uint32_t v) {
    return (word&0xffffff00u)|(uint8_t)v;
}
static inline uint32_t mo_low_half(uint32_t word,uint32_t v) {
    return (word&0xffff0000u)|(uint16_t)v;
}
static inline uint32_t mo_change_buttons(uint32_t held,uint32_t changed,uint32_t down) {
    return (uint8_t)down ? held|changed : held&~changed;
}
#endif
