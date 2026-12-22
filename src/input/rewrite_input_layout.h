/* The PC producer, recording hook and action consumer share this pair of
   published words. Keep the two-player order and the recording format. */
#ifndef FC_REWRITE_INPUT_LAYOUT_H
#define FC_REWRITE_INPUT_LAYOUT_H
#include <stdint.h>
enum { PC_INPUT_PLAYERS=2, PC_INPUT_BASE=0x511f38 };
static inline uint32_t pc_input_word(uint32_t player) {
    return PC_INPUT_BASE+4*player;
}
#endif
