/* Included by the desktop session after the window, visit and tape state. */
#ifndef FC_WINDOW_CLOSE_H
#define FC_WINDOW_CLOSE_H
#include <stdio.h>
#include "play_session.h"
#include "gameplay/rewrite_session_layout.h"

static enum { FC_CLOSE_IDLE, FC_CLOSE_DISPATCHED, FC_CLOSE_CONSUMED } window_close;
static const char *window_exit_reason;

/* SDL records intent. Only the main window receiving WM_CLOSE can confirm
   it. Playback posts its own close after checking the recorded endpoint. */
void fc_session_window_message(uint32_t window,uint32_t message){
    if(fc_wide_running() || message!=WM_CLOSE || window_close!=FC_CLOSE_IDLE)return;
    if(!window || window!=hle_first_hwnd())return;
    if(reader.close_posted || (!probe && fc_window_close_requested()))
        window_close=FC_CLOSE_DISPATCHED;
}

/* WM_QUIT normally leads to RequestExit(-1). Consume the dispatch once,
   even when the exit is a different failure or a probe timed out. */
uint32_t fc_session_request_exit(uint32_t requested){
    if(fc_wide_running() || window_close!=FC_CLOSE_DISPATCHED)return requested;
    window_close=FC_CLOSE_CONSUMED;
    if(closing || requested!=UINT32_MAX)return requested;

    window_exit_reason=reader.close_posted?reader.close_reason:"window-close";
    if(!reader.close_posted)fprintf(stderr,"window close requested\n");
    if(tape_running()){
        unsigned phase=MEM32(PC_PHASE);
        /* Pause may already have published a resume for this tick. */
        tape_closed_paused=phase==FC_PHASE_PAUSE && tape_dialog_tick!=tape_tick;
        if(writer.thread && (!visit.active || !visit.live || visit.leaving || !tape_tick || tape_input ||
           (phase!=FC_PHASE_PLAY && phase!=FC_PHASE_BOARD && phase!=FC_PHASE_PAUSE)))
            SDL_SetAtomicInt(&writer.failed,1);
    }
    return 0;
}
#endif
