#ifndef FC_NATIVE_ACTION_GUEST_H
#define FC_NATIVE_ACTION_GUEST_H
#include "native_action.h"
#include "rewrite_input_layout.h"

/* ABI adapter for the action consumer. Both slots use the same
   conversion. Read the selected word once and always publish the result. */
void fc_guest_write_actor_action_mask(void) {
    uint32_t slot = MEM32(g_esp + 8);
    uint32_t published = MEM32(pc_input_word(slot));
    uint32_t mapped = fc_actor_actions(published);
    uint32_t destination = MEM32(g_esp + 4);
    g_eax = published;
    g_ecx = mapped;
    g_edx = destination;
    /* A clear Jink Right leaves the last bit test live. A set bit leaves
       the flags from combining that bit with the full actor word. */
    const uint32_t step_right = FC_INPUT_STEP_RIGHT;
    g_flag_k = FK_TEST;
    g_flag_a = (published & step_right) ? mapped : published;
    g_flag_b = (published & step_right) ? mapped : step_right;
    g_flag_cf = 0;
    MEM32(destination) = mapped;
#ifdef FC_ACTION_PUBLISH
    FC_ACTION_PUBLISH(destination, mapped);
#endif
    g_esp += 4;
}

#endif
