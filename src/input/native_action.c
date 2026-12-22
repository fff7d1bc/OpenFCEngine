#include "native_action.h"

/* Keep the unassigned bit and all lower bits out of the player word. */
uint32_t fc_actor_actions(uint32_t published) {
    const uint32_t same = FC_INPUT_FORWARD | FC_INPUT_BACKWARD | FC_INPUT_TURN_LEFT | FC_INPUT_TURN_RIGHT |
                          FC_INPUT_STEP_LEFT | FC_INPUT_STEP_RIGHT | FC_INPUT_CHANGE_TARGET |
                          FC_INPUT_MAP | FC_INPUT_CAMERA | FC_INPUT_ESCAPE;
    return (published & same) |
           (published & FC_BUTTON_GUN ? FC_PLAYER_GUN : 0u) |
           (published & FC_BUTTON_HEAVY ? FC_PLAYER_HEAVY : 0u) |
           (published & FC_BUTTON_SPECIAL ? FC_PLAYER_SPECIAL : 0u) |
           (published & FC_BUTTON_JUMP ? FC_PLAYER_JUMP : 0u) |
           (published & FC_BUTTON_USE ? FC_PLAYER_USE : 0u);
}
