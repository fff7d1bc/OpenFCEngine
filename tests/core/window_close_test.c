/* Exercise the desktop session with a synthetic window, visit and tape.
   The session may read the game phase but has no access to a caller stack. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "gameplay/rewrite_session_layout.h"
#include "platform/native_windowsvc.h"

enum { WM_CLOSE=WV_CLOSE, MAIN=0x100, OTHER=0x101 };
static uint32_t main_window,phase;
static int intent,wide,probe,closing,phase_reads;
static struct { int close_posted; const char *close_reason; } reader;
static struct { int thread,failed; } writer;
static struct { int active,live,leaving; } visit;
static unsigned tape_tick,tape_dialog_tick;
static int tape_input,tape_closed_paused;

static int fc_wide_running(void){return wide;}
static uint32_t hle_first_hwnd(void){return main_window;}
static int fc_window_close_requested(void){return intent;}
static int tape_running(void){return writer.thread || reader.close_posted;}
static uint32_t MEM32(uint32_t address){
    assert(address==PC_PHASE);
    ++phase_reads;
    return phase;
}
static void SDL_SetAtomicInt(int *flag,int value){
    assert(flag==&writer.failed && writer.thread && value==1);
    *flag=value;
}
#include "core/window_close.h"

static void reset(void){
    window_close=FC_CLOSE_IDLE;
    window_exit_reason=NULL;
    main_window=MAIN;
    intent=visit.active=visit.live=writer.thread=1;
    wide=probe=closing=phase_reads=visit.leaving=writer.failed=reader.close_posted=0;
    reader.close_reason=NULL;
    phase=FC_PHASE_PLAY;
    tape_tick=80;
    tape_dialog_tick=tape_input=tape_closed_paused=0;
}

static void unchanged(uint32_t code){
    assert(fc_session_request_exit(code)==code);
    assert(!window_exit_reason && !phase_reads && !writer.failed && !tape_closed_paused);
}

static void dispatch(void){
    reset();
    unchanged(UINT32_MAX); /* SDL intent alone is insufficient. */
    fc_session_window_message(OTHER,WM_CLOSE);
    unchanged(UINT32_MAX);
    fc_session_window_message(MAIN,WV_DESTROY);
    unchanged(UINT32_MAX);
    main_window=0;
    fc_session_window_message(0,WM_CLOSE);
    unchanged(UINT32_MAX);

    reset();
    intent=0;
    fc_session_window_message(MAIN,WM_CLOSE);
    intent=1;
    unchanged(UINT32_MAX);
    probe=1;
    fc_session_window_message(MAIN,WM_CLOSE);
    unchanged(UINT32_MAX);

    reset();
    wide=1;
    fc_session_window_message(MAIN,WM_CLOSE);
    wide=0;
    unchanged(UINT32_MAX);
    fc_session_window_message(MAIN,WM_CLOSE);
    wide=1;
    unchanged(UINT32_MAX);
    wide=0;
    fc_session_window_message(MAIN,WM_CLOSE);
    assert(!fc_session_request_exit(UINT32_MAX));
    assert(window_exit_reason && !strcmp(window_exit_reason,"window-close"));
    assert(phase_reads==1 && !writer.failed && !tape_closed_paused);
    /* A repeated dispatch cannot validate another exit or change the tape. */
    tape_input=1;
    fc_session_window_message(MAIN,WM_CLOSE);
    assert(fc_session_request_exit(UINT32_MAX)==UINT32_MAX);
    assert(phase_reads==1 && !writer.failed);
}

static void unrelated_exit(void){
    const uint32_t codes[]={0,1,UINT32_MAX-1,0x80000000u};
    for(unsigned i=0;i<sizeof codes/sizeof *codes;i++){
        reset();
        fc_session_window_message(MAIN,WM_CLOSE);
        unchanged(codes[i]);
        unchanged(UINT32_MAX);
    }
    reset();
    fc_session_window_message(MAIN,WM_CLOSE);
    closing=1;
    unchanged(UINT32_MAX);
    closing=0;
    unchanged(UINT32_MAX);
}

static void finish(int failed,int paused){
    unsigned tick=tape_tick;
    fc_session_window_message(MAIN,WM_CLOSE);
    assert(!fc_session_request_exit(UINT32_MAX));
    assert(writer.failed==failed && tape_closed_paused==paused && phase_reads==1);
    assert(tape_tick==tick);
    assert(window_exit_reason && !strcmp(window_exit_reason,"window-close"));
}

static void recording(void){
    reset(); phase=FC_PHASE_BOARD; finish(0,0);
    reset(); phase=FC_PHASE_PAUSE; finish(0,1);
    reset(); phase=FC_PHASE_PAUSE; tape_dialog_tick=tape_tick; finish(0,0);
    reset(); visit.active=0; finish(1,0);
    reset(); visit.live=0; finish(1,0);
    reset(); visit.leaving=1; finish(1,0);
    reset(); tape_tick=0; finish(1,0);
    reset(); tape_input=1; finish(1,0);
    reset(); phase=FC_PHASE_LOADING; finish(1,0);
    reset(); writer.failed=1; finish(1,0);

    reset();
    writer.thread=0; /* Menu close without an active tape. */
    fc_session_window_message(MAIN,WM_CLOSE);
    assert(!fc_session_request_exit(UINT32_MAX));
    assert(!phase_reads && !writer.failed && window_exit_reason);

    reset();
    writer.thread=intent=0;
    probe=reader.close_posted=1;
    reader.close_reason="exit"; /* Keep a legacy recorded reason. */
    fc_session_window_message(OTHER,WM_CLOSE);
    unchanged(UINT32_MAX);
    fc_session_window_message(MAIN,WM_CLOSE);
    assert(!fc_session_request_exit(UINT32_MAX));
    assert(window_exit_reason==reader.close_reason && !tape_closed_paused && phase_reads==1);

    reset();
    writer.thread=intent=0;
    probe=reader.close_posted=1;
    reader.close_reason="window-close";
    phase=FC_PHASE_PAUSE;
    fc_session_window_message(MAIN,WM_CLOSE);
    assert(!fc_session_request_exit(UINT32_MAX));
    assert(window_exit_reason==reader.close_reason && tape_closed_paused && phase_reads==1);
}

int main(void){
    dispatch();
    unrelated_exit();
    recording();
    puts("Window dispatch, exit codes, recording boundaries and playback passed");
    return 0;
}
