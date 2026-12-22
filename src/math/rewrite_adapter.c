/* Caller ABI. C arithmetic and stream state live in portable modules.
   Return values, live flags, saved stack words, hooks and caller cleanup are
   part of the compatibility boundary even when a caller ignores them. */
#include "core/play_session.h"
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "rewrite_adapter.h"
#include "native_math.h"
#include "native_rng.h"

#include "input/native_action_guest.h"
#include "native_bank_guest.h"

static void finish_math(uint32_t result, uint32_t rem, uint32_t trial, uint32_t carry) {
    MEM32(g_esp - 4) = g_esi;
    MEM32(g_esp - 8) = g_edi;
    g_eax = result;
    g_ecx = rem;
    g_edx = trial;
    g_flag_k = FK_DEC;
    g_flag_a = g_flag_b = 1;
    g_flag_cf = carry;
    g_esp += 4;
}
void fc_guest_sqrt_q16(void) {
    uint32_t arg = MEM32(g_esp + 4);
    uint32_t q = fc_root_q16(arg);
    uint32_t rem = (uint32_t)(((uint64_t)arg << 16) - (uint64_t)q * q);
    finish_math(q, rem, 2 * (q & ~1u) + 1, !(q & 1));
}
void fc_guest_reciprocal(void) {
    uint32_t arg = MEM32(g_esp + 4);
    uint32_t q = fc_reciprocal(arg);
    uint32_t rem = 0u - q * arg;
    finish_math(q, rem & 0x80000000u, rem << 1, rem >> 31);
}
static void draw_from(uint32_t base, uint32_t cursor) {
    uint32_t position=MEM32(cursor);
    if (position>FC_RING_WORDS) abort();
    /* A draw touches just two words. Publish the cursor before either
       read, as in the original animation and actor call sequences. */
    uint32_t index=fc_draw_slot(position);
    MEM32(cursor)=index;
    uint32_t lag=MEM32(base+4*fc_draw_lag(index));
    uint32_t old=MEM32(base+4*index);
    FcDraw draw=fc_mix_draw(index,old,lag);
    MEM32(base + 4 * draw.slot) = draw.value;
    g_eax = g_edx = draw.value;
    g_ecx = draw.addend;
    g_flag_k = FK_ADD;
    g_flag_a = draw.previous;
    g_flag_b = draw.addend;
    g_flag_cf = draw.value < draw.previous;
    g_esp += 4;
}

void fc_guest_rng_draw_primary(void) { draw_from(0x4a2b08, 0x50e370); }
void fc_guest_rng_draw_secondary(void) { draw_from(0x4a2ab8, 0x50e36c); }

void fc_guest_rng_seed_step(void) {
    FcSeedStep result = fc_next_seed(MEM32(0x48c288));
    g_eax = MEM32(0x48c288) = result.value;
    g_ecx = result.correction;
    g_edx = result.high_component;
    g_flag_k = FK_CMP;
    g_flag_a = result.folded;
    g_flag_b = result.correction;
    g_flag_cf = 0;
    g_esp += 4;
}

void fc_guest_rng_seed_streams(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_seed();
#endif
    /* Keep all 40 observable scalar invocations, including tracing, in order.
       The recorder has already supplied the actual seed in RECOMP_ENTER. */
    const uint32_t bases[] = {0x4a2b08, 0x4a2ab8};
    uint32_t saved = g_esi;
    MEM32(0x48c288) = MEM32(g_esp + 4);
    g_esp -= 4;
    MEM32(g_esp) = saved;
    g_eax = FC_RING_WORDS;
    MEM32(0x50e370) = FC_RING_WORDS;
    MEM32(0x50e36c) = FC_RING_WORDS;
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t end = bases[i] + 4 * FC_RING_WORDS;
        for (g_esi = bases[i]; g_esi < end; g_esi += 4) {
            g_esp -= 4;
            MEM32(g_esp) = RECOMP_RETADDR;
            FC_ENTRY(fc_guest_rng_seed_step)();
            g_cur_func = 0x43ff20;
            MEM32(g_esi) = g_eax;
            g_flag_k = FK_CMP;
            g_flag_a = g_esi + 4;
            g_flag_b = end;
            g_flag_cf = g_flag_a < end;
        }
    }
    g_esi = saved;
    g_esp += 8;
}
