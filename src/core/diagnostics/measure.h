/* The existing frame hook measures submission. The live output observer
   below it follows that frame through the presenter on the same clock. */
static Uint64 frequency, epoch;
static unsigned sample_us, update_us, draw_us, last_present, pending, prev_phase;
static unsigned scene_us,unlock_us;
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

#ifdef FC_DESKTOP_PLAYER
/* A map can draw without advancing the world. Exclude idle repaints
   and start a fresh pair after focus changes, pauses or map visits. */
static void measure_output(int playable,int world,int classic,unsigned previous){
    FcOutputTiming *t=&visit.output;
    t->armed=0;
    if(!previous || (playable && !world))fc_output_break(t);
    if(!world)return;
    SDL_Window *window=fc_game_window();
    SDL_WindowFlags flags=window?SDL_GetWindowFlags(window):0;
    if(!(flags&SDL_WINDOW_INPUT_FOCUS) || flags&(SDL_WINDOW_HIDDEN|SDL_WINDOW_MINIMIZED) ||
       draw_us-sample_us>scene_us-sample_us || scene_us-sample_us>unlock_us-sample_us ||
       unlock_us-sample_us>visit.last-sample_us){
        fc_output_break(t);
        return;
    }
    t->frame=(FcOutputFrame){.update=updates,.tape=writer.thread?tape_tick:0,
        .delta=MEM32(0x511f58),.hd=!classic,.sample=sample_us,.draw=draw_us,
        .scene=scene_us,.unlock=unlock_us,.hook=visit.last};
    t->armed=1;
}
#endif
