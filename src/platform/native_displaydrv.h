/* The original software driver populates this bank with the loop's
   initial 0xbff word. Colors are only converted by retired backends. */
#ifndef FC_NATIVE_DISPLAYDRV_H
#define FC_NATIVE_DISPLAYDRV_H
#include "native_displayinit.h"
#include <stdint.h>

enum {
    DRV_BANK_START=0x1ba000,
    DRV_BANK_ROWS=48, DRV_BANK_COLUMNS=64,
    DRV_BANK_WORDS=DRV_BANK_ROWS*DRV_BANK_COLUMNS, DRV_BANK_TAIL=32
};
static inline uint32_t drv_advance(uint32_t cursor,uint32_t phase) {
    /* cursor addresses the repeated last pixel. Three rows advance to
       the next plane, then the fourth wraps to the next physical row. */
    return phase?cursor+0x1780:cursor-0x4680;
}
static inline uint32_t drv_low(uint32_t word,uint32_t byte) {
    return (word&0xffffff00u)|(byte&255u);
}
#endif
