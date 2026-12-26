/* Exercise the session counters with a synthetic mission and host clock. */
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "gameplay/rewrite_session_layout.h"
#include "core/play_refresh.h"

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

static void present(FcOutputTiming *t,unsigned image,unsigned sample,unsigned work,unsigned output){
    t->armed=1;
    t->frame.update++;
    t->frame.sample=sample;
    t->frame.unlock=sample+work;
    t->frame.hook=t->frame.unlock+500;
    fc_output_return(t,image,t->frame.hook+100,t->frame.hook+output);
    assert(!t->armed);
}

static void presentation_pacing(void){
    FcOutputTiming t={0};
    unsigned base=UINT_MAX-39999;
    /* Samples stay 27 ms apart. The late return crosses the clock wrap,
       then an early return restores the average. */
    present(&t,1,base,4500,1000);
    present(&t,2,base+27000,4500,1000);
    present(&t,3,base+54000,6500,9000);
    assert(t.before==27000 && t.longest==37000 && !t.after);
    present(&t,4,base+81000,4500,1000);
    assert(t.intervals==3 && t.shortest==17000 && t.after==17000);
    assert(t.under23==1 && t.over30==1 && t.over33==1 && !t.over50);
    assert(t.sample_gap==27000 && t.hook_gap==29000);
    assert(t.worst.update==3 && t.worst.image==3 && t.worst.end==30000);
    assert(t.max_work==6500 && t.work_update==3 && t.max_output==9000 && t.output_update==3);
}

static void presentation_breaks(void){
    FcOutputTiming t={0};
    t.frame.hd=1;
    present(&t,10,0,4500,1000);
    present(&t,10,27000,4500,1000);
    present(&t,12,54000,4500,1000);
    assert(t.intervals==1 && t.repeats==1 && t.missed==1 && t.over50==1 && t.longest==54000);

    /* A pause cancels an armed return. A mode change restarts image IDs. */
    t.armed=1;
    fc_output_break(&t);
    fc_output_return(&t,0,0,0);
    assert(!t.linked && !t.unavailable);
    present(&t,90,6000000,4500,1000);
    t.frame.hd=0;
    present(&t,1,6100000,4500,1000);
    present(&t,0,6127000,4500,1000);
    present(&t,4,6200000,4500,1000);
    present(&t,5,6227000,4500,1000);
    assert(t.intervals==2 && t.unavailable==1 && t.missed==1 && t.shortest==27000);
    assert(t.longest==54000 && !t.before && !t.after);
}

static void completed_picture(void){
    FcPlayRefresh r={0};
    fc_play_unlock(&r,0,0);
    assert(!fc_play_refresh_due(r,0));
    r.requested=1;
    assert(fc_play_refresh_due(r,0));
    assert(!fc_play_refresh_due(r,1));
    /* Repeated checks before the frame hook see the same decision. */
    assert(fc_play_refresh_due(r,0));
    r=(FcPlayRefresh){.requested=1};
    fc_play_unlock(&r,1,1);
    assert(!fc_play_refresh_due(r,0));
    fc_play_unlock(&r,1,0);
    assert(!fc_play_refresh_due(r,0));
    fc_play_unlock(&r,1,1);
    assert(fc_play_refresh_due(r,0));
    r.tactical=1;
    assert(!fc_play_refresh_due(r,0));
    r=(FcPlayRefresh){.requested=1};
    assert(!fc_play_refresh_due(r,0));
    fc_play_unlock(&r,1,2);
    assert(!fc_play_refresh_due(r,0));
}

int main(void){
    completed_picture();
    tactical_map();
    pause_and_wrap();
    presentation_pacing();
    presentation_breaks();
}
