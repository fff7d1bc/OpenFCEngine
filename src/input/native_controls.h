#ifndef FC_NATIVE_CONTROLS_H
#define FC_NATIVE_CONTROLS_H
#include "native_action.h"

/* Preserve poll order, even when two actions are bound to the same key.
   Escape is a shared binding searched separately from the player's list. */
enum { FC_PERSONAL_BINDINGS=14, FC_INPUT_POLLS=FC_PERSONAL_BINDINGS+1 };
typedef struct { unsigned slot; uint32_t action; } FcBindingPoll;

static inline FcBindingPoll fc_binding_poll(unsigned step) {
    static const FcBindingPoll polls[FC_INPUT_POLLS]={
        {0,FC_INPUT_FORWARD}, {1,FC_INPUT_BACKWARD}, {2,FC_INPUT_TURN_RIGHT}, {3,FC_INPUT_TURN_LEFT},
        {4,FC_BUTTON_GUN}, {12,FC_BUTTON_HEAVY}, {6,FC_BUTTON_SPECIAL},
        {7,FC_BUTTON_JUMP}, {5,FC_BUTTON_USE}, {8,FC_INPUT_MAP}, {10,FC_INPUT_STEP_LEFT},
        {11,FC_INPUT_STEP_RIGHT}, {13,FC_INPUT_CHANGE_TARGET}, {9,FC_INPUT_CAMERA}, {0,FC_INPUT_ESCAPE}
    };
    return polls[step];
}

/* These are the six F10 shortcuts. A one-poll tap goes directly from
   pressed to idle. Only a held key produces the released state. */
enum FcShortcutState { FC_KEY_IDLE, FC_KEY_HELD, FC_KEY_RELEASED, FC_KEY_PRESSED };
static inline enum FcShortcutState fc_shortcut_transition(uint8_t previous,int down) {
    if (down) return previous ? FC_KEY_HELD : FC_KEY_PRESSED;
    return previous==FC_KEY_HELD ? FC_KEY_RELEASED : FC_KEY_IDLE;
}

static inline int fc_axis_pressed(int32_t value,unsigned direction) {
    return direction&1 ? value>0 : value<0;
}
#endif
