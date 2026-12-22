#include "recomp_types.h"
#include "native_timer.h"
#include "rewrite_timer.h"
#include "gameplay/rewrite_session_layout.h"

void fc_guest_timer(void) {
    uint32_t base = MEM32(PC_SCRIPT_TIMERS);
    MEM32(g_esp - 4) = g_esi;
    uint32_t elapsed = MEM32(g_esp + 4);
    FcTimerStep step;
    for (unsigned i = 0; i < FC_MISSION_TIMERS; ++i) {
        uint32_t slot = base + 4*i;
        step = fc_advance_timer(MEM32(slot), elapsed);
        if (step.store) MEM32(slot) = step.value;
    }
    g_eax = step.value;
    g_ecx = base + 4*FC_MISSION_TIMERS;
    g_edx = 0;
    /* The final decrement preserves carry from advancing the last slot. */
    g_flag_k = FK_DEC;
    g_flag_a = g_flag_b = 1;
    g_flag_cf = g_ecx < 4;
    g_esi = MEM32(g_esp - 4);
    g_esp += 4;
}
