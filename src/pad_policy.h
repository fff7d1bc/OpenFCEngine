/* Decisions that depend on the input mode rather than SDL hardware. */
#ifndef FC_PAD_POLICY_H
#define FC_PAD_POLICY_H
#include "pad_layout.h"
#include "native_action.h"

typedef enum fc_pad_mode {
    FC_PAD_OFF=0, FC_PAD_MENU, FC_PAD_PANEL, FC_PAD_PLAY, FC_PAD_RESULTS,
    FC_PAD_SETUP, FC_PAD_REMAP, FC_PAD_TEST, FC_PAD_LOADING
} fc_pad_mode;

enum FcPadGate { WAIT_NEUTRAL, MOVEMENT_ONLY, ARMED };
enum FcPadConfirm { FC_CONFIRM_RELEASED, FC_CONFIRM_CLICK, FC_CONFIRM_RETURN };

/* The route belongs to the whole A press. Switching between the stick
   and D-pad while holding A can only affect the next press. */
static inline enum FcPadConfirm fc_pad_confirm(enum FcPadConfirm previous,
                                               int held, int navigate) {
    if (!held) return FC_CONFIRM_RELEASED;
    if (previous!=FC_CONFIRM_RELEASED) return previous;
    return navigate?FC_CONFIRM_RETURN:FC_CONFIRM_CLICK;
}

/* On a start or automatic advance the game can briefly visit a menu.
   Carry only movement and only from a device that was already armed. */
static inline enum FcPadGate fc_pad_transition(enum FcPadGate prior, int direct,
                                                fc_pad_mode from, fc_pad_mode to, int begin) {
    if (!direct || prior==WAIT_NEUTRAL) return WAIT_NEUTRAL;
    if (to!=FC_PAD_MENU && to!=FC_PAD_LOADING && !begin) return WAIT_NEUTRAL;
    switch (from) {
    case FC_PAD_SETUP: case FC_PAD_MENU: case FC_PAD_PLAY: case FC_PAD_LOADING:
        return MOVEMENT_ONLY;
    default:
        return WAIT_NEUTRAL;
    }
}

/* Action IDs are persisted in the profile. Keep the saved order even
   when a preset moves an action to a different physical button. */
static inline uint32_t fc_pad_buttons(const fc_pad_layout *layout, unsigned held) {
    static const uint32_t masks[]={
        [FC_BIND_USE]=FC_BUTTON_USE, [FC_BIND_JUMP]=FC_BUTTON_JUMP,
        [FC_BIND_HEAVY]=FC_BUTTON_HEAVY, [FC_BIND_MAP]=FC_INPUT_MAP,
        [FC_BIND_STRAFE_LEFT]=FC_INPUT_STEP_LEFT, [FC_BIND_STRAFE_RIGHT]=FC_INPUT_STEP_RIGHT,
        [FC_BIND_SPECIAL]=FC_BUTTON_SPECIAL, [FC_BIND_GUN]=FC_BUTTON_GUN,
        [FC_BIND_CAMERA]=FC_INPUT_CAMERA, [FC_BIND_TARGET]=FC_INPUT_CHANGE_TARGET
    };
    _Static_assert(sizeof masks/sizeof *masks==FC_PAD_ACTIONS,"missing gamepad action mask");
    uint32_t actions=0;
    for (unsigned i=0;i<FC_PAD_CONTROLS;i++) {
        unsigned action=layout->binding[i];
        if ((held&(1u<<i)) && action<FC_PAD_ACTIONS) actions|=masks[action];
    }
    return actions;
}

/* The local PA scoreboard accepts two actions. Its MAP check precedes
   CAMERA. Back also exits when Camera has been moved or cleared. */
static inline uint32_t fc_pad_board_action(const fc_pad_layout *layout, unsigned held) {
    uint32_t actions=fc_pad_buttons(layout,held);
    if (actions&FC_INPUT_MAP) return FC_INPUT_MAP;
    if ((actions&FC_INPUT_CAMERA) || (held&(1u<<FC_PAD_BACK))) return FC_INPUT_CAMERA;
    return 0;
}

/* Preserve the game's digital timing and speed. Resolve conflicts by game
   action after mapping both sticks, so a left step and a right turn coexist. */
static inline uint32_t fc_stick_movement(unsigned role, int x, int y) {
    if (role==FC_STICK_OFF) return 0;
    uint32_t horizontal=fc_stick_strafes(role) ?
        (x<0 ? FC_INPUT_STEP_LEFT : x>0 ? FC_INPUT_STEP_RIGHT : 0u) :
        fc_directions(x<0,x>0,0,0);
    return horizontal | (fc_stick_moves(role) ? fc_directions(0,0,y<0,y>0) : 0u);
}
static inline uint32_t fc_pad_combine(uint32_t movement, uint32_t buttons) {
    const uint32_t turn=FC_INPUT_TURN_LEFT | FC_INPUT_TURN_RIGHT;
    const uint32_t travel=FC_INPUT_FORWARD | FC_INPUT_BACKWARD;
    const uint32_t step=FC_INPUT_STEP_LEFT | FC_INPUT_STEP_RIGHT;
    uint32_t result=movement | buttons;
    if ((result & turn)==turn) result&=~turn;
    if ((result & travel)==travel) result&=~travel;
    /* Leave pre-existing button-only combinations alone. */
    if ((movement & step) && (result & step)==step) result&=~step;
    return result;
}
#endif
