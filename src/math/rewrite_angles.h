#ifndef FC_REWRITE_ANGLES_H
#define FC_REWRITE_ANGLES_H
#include "native_euler.h"
#include "transform_layout.h"
#include "platform/game_memory.h"

/* The startup tables remain live parts of the world image. A signed
   bearing index may reach neighboring words, including the wave tail. */
static inline const volatile uint16_t *pc_quarter_wave(void) {
    return fc_game_pointer(PC_QUARTER_WAVE);
}
static inline const volatile uint32_t *pc_bearing_knots(void) {
    return fc_game_pointer(PC_BEARING_KNOTS);
}
#endif
