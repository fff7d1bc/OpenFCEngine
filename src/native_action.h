#ifndef FC_NATIVE_ACTION_H
#define FC_NATIVE_ACTION_H
#include <stdint.h>

/* Keyboard, gamepad and the two words in a recording all use these masks.
   The action consumer moves five of them before the player sees them. */
enum FcSharedAction {
    FC_INPUT_ESCAPE=0x00010000u,       FC_INPUT_CAMERA=0x00040000u,
    FC_INPUT_MAP=0x00080000u,          FC_INPUT_STEP_LEFT=0x00100000u,
    FC_INPUT_STEP_RIGHT=0x00200000u,   FC_INPUT_CHANGE_TARGET=0x00800000u,
    FC_INPUT_TURN_LEFT=0x10000000u,    FC_INPUT_TURN_RIGHT=0x20000000u,
    FC_INPUT_FORWARD=0x40000000u,      FC_INPUT_BACKWARD=0x80000000u
};
enum FcPublishedAction {
    FC_BUTTON_USE=0x00400000u,     FC_BUTTON_JUMP=0x01000000u,
    FC_BUTTON_SPECIAL=0x02000000u, FC_BUTTON_HEAVY=0x04000000u,
    FC_BUTTON_GUN=0x08000000u
};
enum FcPlayerAction {
    FC_PLAYER_HEAVY=0x00400000u, FC_PLAYER_SPECIAL=0x01000000u,
    FC_PLAYER_USE=0x02000000u,   FC_PLAYER_GUN=0x04000000u,
    FC_PLAYER_JUMP=0x08000000u
};

static inline uint32_t fc_directions(int left,int right,int up,int down) {
    return (up?FC_INPUT_FORWARD:0u) | (down?FC_INPUT_BACKWARD:0u) |
           (left?FC_INPUT_TURN_LEFT:0u) | (right?FC_INPUT_TURN_RIGHT:0u);
}

/* Convert one already resolved input sample to the actor's action layout.
   The caller owns slot selection and all held/edge state. */
uint32_t fc_actor_actions(uint32_t published);

#endif
