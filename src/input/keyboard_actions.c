#include "input/desktop_events.h"
#include "keyboard_actions.h"
#include "rewrite_input_layout.h"
#include "core/play_session.h"
#include "platform/records.h"

enum { FC_KEY_BINDINGS=0x511c20, FC_ESCAPE_BINDING=0x48afa0 };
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
    const volatile uint32_t *escape=fc_game_pointer(FC_ESCAPE_BINDING);
    for (unsigned player=0;player<PC_INPUT_PLAYERS;player++) {
        unsigned offset=player*FC_KEYS_PER_PLAYER*2*sizeof(uint32_t);
        const volatile uint32_t *bindings=fc_game_pointer(FC_KEY_BINDINGS+offset);
        fc_set_u32(pc_input_word(player),fc_keyboard_actions(bindings,escape,fc_key_bits));
    }
}
