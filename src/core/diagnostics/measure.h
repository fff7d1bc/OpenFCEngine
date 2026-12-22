/* Frame hook precedes SDL output. This observes submission, never display scanout. */
static Uint64 frequency, epoch;
static unsigned sample_us, update_us, draw_us, last_present, pending, prev_phase;
static unsigned micros(void) {
    if (!frequency) {
        frequency=SDL_GetPerformanceFrequency();
        epoch=SDL_GetPerformanceCounter();
    }
    return (unsigned)((SDL_GetPerformanceCounter()-epoch)*1000000ULL/frequency);
}
#if defined(FC_DESKTOP_PLAYER) && defined(FC_COMPILED_BOOT)
#include "ui/rewrite_front_wait.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/missions/native_frame_wait.h"
static FcWaitSamples frame_waits;

static void wait_for_host(int gameplay) {
    /* The guest lock protects both the samples and the machine state.
       Include time spent regaining it in the observed wait. */
    Uint64 begin=SDL_GetPerformanceCounter();
    hle_block_begin();
    SDL_Delay(FC_FRONT_WAIT_MS);
    hle_block_end();
    Uint64 spent=SDL_GetPerformanceCounter()-begin;
    Uint64 hz=SDL_GetPerformanceFrequency();
    fc_frame_wait_observed(&frame_waits,spent,hz,gameplay);
}

void fc_wait_frontend(void) {
    wait_for_host(0);
}

void fc_wait_live_frame(void) {
    /* A recording of real play keeps the ordinary live clock.
       A playback or scripted check supplies its own time samples. */
    if (probe || !fc_frame_can_wait(frame_waits,visit.live,visit.leaving,MEM32(PC_PHASE)==4))
        return;
    wait_for_host(1);
}
#endif
static void timing(void) {
    if (!pending) return;
    unsigned submitted=micros();
    unsigned phase=MEM32(0x511fb8);
    visit_frame(submitted,phase,update_us,draw_us);
    if(run || !last_present || phase!=prev_phase || updates%300==0) {
        fprintf(stderr,"frame_us %u %u %u %u %u %u %u\n",updates,sample_us,update_us,draw_us,
                submitted,last_present?submitted-last_present:0,phase);
    }
    prev_phase=phase;
    last_present=submitted;
    pending=0;
}
