#ifndef FC_NATIVE_BANK_GUEST_H
#define FC_NATIVE_BANK_GUEST_H
#include "native_bank.h"

/* Keep the guest access order even for overlapping input and history.
   Each lane always publishes. The flight caller applies its own Y damping. */
void fc_guest_smooth_vector_history(void) {
    uint32_t history = MEM32(g_esp + 8);
    MEM32(g_esp - 4) = g_esi;
    uint32_t prior_x = MEM32(history);
    uint32_t request = MEM32(g_esp + 4);
    uint32_t x = fc_bank_step(prior_x, MEM32(request)).value;
    MEM32(history) = x;
#ifdef FC_BANK_PUBLISH
    FC_BANK_PUBLISH(history, x);
#endif
    uint32_t prior_y = MEM32(history + 4);
    uint32_t fresh_y = MEM32(request + 4);
    uint32_t prior_z = MEM32(history + 8);
    uint32_t y = fc_bank_step(prior_y, fresh_y).value;
    MEM32(history + 4) = y;
#ifdef FC_BANK_PUBLISH
    FC_BANK_PUBLISH(history + 4, y);
#endif
    uint32_t fresh_z = MEM32(request + 8);
    g_esi = MEM32(g_esp - 4);
    FcBankStep last = fc_bank_step(prior_z, fresh_z);
    g_eax = history;
    g_ecx = last.value;
    g_edx = last.weighted;
    g_flag_k = FK_EFLAGS;
    g_flag_a = recomp_flags_pack(last.value, last.carry, 0, 0);
    g_flag_b = 0;
    g_flag_cf = last.carry;
    MEM32(history + 8) = last.value;
#ifdef FC_BANK_PUBLISH
    FC_BANK_PUBLISH(history + 8, last.value);
#endif
    g_esp += 4;
}

#endif
