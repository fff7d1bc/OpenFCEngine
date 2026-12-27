#include "recomp_types.h"
#include "native_timer.h"
#include "rewrite_timer.h"
#include "gameplay/rewrite_session_layout.h"

static uint32_t read_slot(void *context, unsigned slot) {
    uint32_t base = *(const uint32_t *)context;
    return MEM32(base + 4*slot);
}
static void write_slot(void *context, unsigned slot, uint32_t value) {
    uint32_t base = *(const uint32_t *)context;
    MEM32(base + 4*slot) = value;
}

/* Capture the bank before saving the caller's word. A timer can alias
   that word, the elapsed argument or the pointer to the bank itself. */
static inline uint32_t timer_base(uint32_t frame) {
    uint32_t base = MEM32(PC_SCRIPT_TIMERS);
    MEM32(frame - 4) = g_esi;
    return base;
}
static inline void advance(uint32_t frame, uint32_t base, uint32_t elapsed) {
    const FcTimerBank bank = {&base, read_slot, write_slot};
    g_eax = fc_advance_mission_timers(&bank, elapsed);
    g_ecx = base + 4*FC_MISSION_TIMERS;
    g_edx = 0;
    g_esi = MEM32(frame - 4);
}

void fc_update_script_timers(uint32_t elapsed, uint32_t frame) {
    advance(frame, timer_base(frame), elapsed);
}

void fc_guest_timer(void) {
    uint32_t base = timer_base(g_esp);
    advance(g_esp, base, MEM32(g_esp + 4));
    /* The final decrement preserves carry from advancing the last slot. */
    g_flag_k = FK_DEC;
    g_flag_a = g_flag_b = 1;
    g_flag_cf = g_ecx < 4;
    g_esp += 4;
}
