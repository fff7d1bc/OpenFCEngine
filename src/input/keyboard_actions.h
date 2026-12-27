#ifndef FC_KEYBOARD_ACTIONS_H
#define FC_KEYBOARD_ACTIONS_H
#include "native_controls.h"

enum { FC_KEYS_PER_PLAYER=16, FC_SHORTCUT_COUNT=6, FC_VK_F1=0x70, FC_VK_F10=0x79 };

typedef uint8_t (*FcKeyState)(uint32_t key);
typedef struct { uint8_t key[FC_SHORTCUT_COUNT]; } FcShortcutKeys;

/* Each binding in a control profile is a pair of words, device and key.
   The controller path contributes its own actions after this sample. */
static inline uint32_t fc_keyboard_actions(const volatile uint32_t *bindings,
                                           const volatile uint32_t *escape,FcKeyState read) {
    uint32_t actions=0;
    for (unsigned i=0;i<FC_INPUT_POLLS;i++) {
        FcBindingPoll poll=fc_binding_poll(i);
        const volatile uint32_t *pair=poll.action==FC_INPUT_ESCAPE?escape:bindings+2*poll.slot;
        if (!pair[0] && (read(pair[1])&0x80u)) actions|=poll.action;
    }
    return actions;
}

/* Record key edges even without F10. Holding F1 and then pressing F10
   does not count as a new shortcut. Later function keys win ties. */
static inline unsigned fc_keyboard_shortcut(FcShortcutKeys *state,FcKeyState read) {
    int modified=(read(FC_VK_F10)&0x80u)!=0;
    unsigned selected=0;
    for (unsigned i=0;i<FC_SHORTCUT_COUNT;i++) {
        int down=(read(FC_VK_F1+i)&0x80u)!=0;
        state->key[i]=(uint8_t)fc_shortcut_transition(state->key[i],down);
        if (modified && state->key[i]==FC_KEY_PRESSED) selected=i+1;
    }
    return selected;
}
void fc_reset_shortcuts(void);
unsigned fc_read_shortcuts(void);
void fc_sample_players(void);
#endif
