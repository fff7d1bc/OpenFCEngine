/* The PC producer, recording hook and action consumer share this pair of
   published words. Keep the two-player order and the recording format. */
#ifndef FC_REWRITE_INPUT_LAYOUT_H
#define FC_REWRITE_INPUT_LAYOUT_H
#include <stdint.h>
/* Each device/key pair occupies two words. controls.txt supplies 14
   actions per player. Each fallback preset includes one reserved pair.
   Live tables have 16 slots and share a separate Escape binding. */
enum {
    PC_INPUT_PLAYERS=2, PC_INPUT_BASE=0x511f38,
    PC_KEY_BINDINGS=0x511c20, PC_KEY_ESCAPE=0x48afa0,
    PC_KEY_NAMES=0x48b2e8, PC_DEVICE_NAMES=0x48b488,
    PC_PAD_NAMES=0x48b498, PC_UNKNOWN_KEY=0x48b540,
    PC_KEY_PRESETS=0x48afb8, PC_KEY_PRESET_COUNT=3,
    PC_BINDING_BYTES=8, PC_PRESET_ROWS=15, PC_LIVE_ROWS=16
};
static inline uint32_t pc_key_preset(uint32_t player,uint32_t preset) {
    return PC_KEY_PRESETS+(player*PC_KEY_PRESET_COUNT+preset)*PC_PRESET_ROWS*PC_BINDING_BYTES;
}
static inline uint32_t pc_key_row(uint32_t player,uint32_t row) {
    return PC_KEY_BINDINGS+(player*PC_LIVE_ROWS+row)*PC_BINDING_BYTES;
}
static inline uint32_t pc_input_word(uint32_t player) {
    return PC_INPUT_BASE+4*player;
}
#endif
