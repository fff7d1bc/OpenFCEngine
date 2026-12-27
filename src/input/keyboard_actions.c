#include "input/desktop_events.h"
#include "keyboard_actions.h"
#include "rewrite_input_layout.h"
#include "core/play_session.h"
#include "platform/records.h"

static FcShortcutKeys shortcuts;

void fc_reset_shortcuts(void) {
    shortcuts=(FcShortcutKeys){0};
}

unsigned fc_read_shortcuts(void) {
    return fc_keyboard_shortcut(&shortcuts,fc_key_bits);
}

/* Both players share one clock sample and the Escape binding. The session
   applies pad input and replay overrides later, when commands are published. */
void fc_sample_players(void) {
    fc_session_sample_input();
    const volatile uint32_t *escape=fc_game_pointer(PC_KEY_ESCAPE);
    for (unsigned player=0;player<PC_INPUT_PLAYERS;player++) {
        const volatile uint32_t *bindings=fc_game_pointer(pc_key_row(player,0));
        fc_set_u32(pc_input_word(player),fc_keyboard_actions(bindings,escape,fc_key_bits));
    }
}
