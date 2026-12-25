/* Exercise the session counters with a synthetic mission and host clock. */
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "gameplay/rewrite_session_layout.h"

typedef uint32_t Uint32;
static unsigned updates,samples,start,g_eax;
static Uint32 SDL_GetTicks(void){return 0;}
static uint32_t MEM32(uint32_t address){return address==PC_PHASE?FC_PHASE_PLAY:0;}
#define MEM8 MEM32
#define MEM16 MEM32
#define ASTR(index) "missions/M2c"
static void open_file(void){g_eax=1;}
typedef struct {const char *name; void (*fn)(void);} win32hle_shim;
static const win32hle_shim win32hle_kernel32_ext[]={{"CreateFileA",open_file},{NULL,NULL}};
static void hle_fatal(const char *msg){(void)msg; abort();}
#include "core/diagnostics/missions.h"

static void step(void){
    int first=!visit.live;
    ++samples;
    ++updates;
    assert(visit_update()==first);
}

static void tactical_map(void){
    observe_file();
    step();
    visit_frame(10000,FC_PHASE_PLAY,7900,8000);
    assert(visit.frame_update_draw_us==100 && !visit.intervals);
    /* A map continues to submit frames, including a real slow frame. */
    ++samples;
    visit_frame(37000,FC_PHASE_PLAY,7900,36000);
    assert(!visit.frame_update_draw_us);
    ++samples;
    visit_frame(97000,FC_PHASE_PLAY,7900,95000);
    assert(visit.intervals==2 && visit.elapsed_us==87000 && visit.draw_submit_us==3000);
    assert(visit.slowest==60000 && visit.over33==1 && visit.over50==1 && !visit.over100);
    assert(!visit.update_intervals && !visit_mean_update_draw_us());

    /* An unsubmitted world step must not get attached to a later map. */
    step();
    ++samples;
    visit_frame(124000,FC_PHASE_PLAY,99000,122000);
    assert(!visit.frame_update_draw_us && !visit.update_intervals);
    step();
    visit_frame(151000,FC_PHASE_PLAY,148000,148000);
    assert(!visit.frame_update_draw_us && visit.update_intervals==1);
    step();
    visit_frame(268000,FC_PHASE_PLAY,152000,262000);
    assert(visit.frame_update_draw_us==110000 && visit.over100==1);
    /* A second submission cannot consume the same step twice. */
    visit_frame(295000,FC_PHASE_PLAY,152000,292000);
    assert(!visit.frame_update_draw_us && visit.update_intervals==2);
    assert(visit.intervals==6 && visit_mean_update_draw_us()==55000);
    visit_close("leave");
}

static void pause_and_wrap(void){
    observe_file();
    step();
    visit_frame(UINT_MAX-900,FC_PHASE_PLAY,UINT_MAX-1500,UINT_MAX-1200);
    step();
    visit_frame(40,FC_PHASE_PLAY,UINT_MAX-60,5);
    assert(visit.intervals==1 && visit.elapsed_us==941 && visit.draw_submit_us==35);
    assert(visit.frame_update_draw_us==66 && visit_mean_update_draw_us()==66);

    /* A modal resume can occur with or without a submitted pause frame. */
    audio_point("pause");
    visit.last=0; /* dialog.h */
    step();
    visit_frame(6800040,FC_PHASE_PLAY,6798000,6799000);
    assert(visit.frame_update_draw_us==1000 && visit.intervals==1);
    step();
    visit_frame(6827040,FC_PHASE_PAUSE,6824000,6825000);
    ++samples;
    visit_frame(13627040,FC_PHASE_PLAY,6824000,13625000);
    assert(!visit.frame_update_draw_us && visit.intervals==1);
    step();
    visit_frame(13654040,FC_PHASE_PLAY,13652000,13652100);
    assert(visit.intervals==2 && visit.update_intervals==2 && visit.slowest==27000);
    assert(visit_mean_update_draw_us()==83 && !visit.over33);
    visit_close("leave");
}

int main(void){
    tactical_map();
    pause_and_wrap();
}
