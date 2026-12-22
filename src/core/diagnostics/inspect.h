static unsigned ticks, rendered, updates, samples, rng_calls;
static unsigned long long nentry;
static uint32_t ring[512];
#include "missions.h"
#include "input/escape.h"
#include "observe.h"
#include "measure.h"
#include "input/rewrite_input_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/missions/rewrite_region_layout.h"
#ifdef FC_DESKTOP_PLAYER
static int close_dispatched;
static const char *window_exit_reason;
/* The mission pump runs between published inputs. A tactical map can
   suspend world updates, so compare update counts independently of T.
   The pause dialog owns the final marks and assists of a paused close. */
static int replay_window_close(int in_pause){
    if(!reader.close_tick || reader.close_tick!=tape_tick || reader.close_posted ||
       reader.close_in_pause!=in_pause || reader.finished)return 0;
    unsigned phase=MEM32(PC_PHASE);
    if(!in_pause && phase==FC_PHASE_PAUSE)return 0; /* A recorded resume must run first. */
    if(!reader.started || !tape_running() || tape_input || !visit.active || !visit.live ||
       visit.leaving || tape_follow || reader.tick!=tape_tick || reader.observed!=reader.states ||
       (in_pause?phase!=FC_PHASE_PAUSE:phase!=FC_PHASE_PLAY && phase!=FC_PHASE_BOARD))
        hle_fatal("invalid replay close at %u phase=%u",tape_tick,phase);
    tape_expect_end(tape_tick,reader.close_reason,in_pause);
    reader.close_posted=1;
    hle_post_message(hle_first_hwnd(),WM_CLOSE,0,0);
    return 1;
}
static int local_player_input(void){
    /* Local missions always publish the pad to player one. The save
       count and split flag can still describe the last visit on load. */
    return !reader.file && visit.active && !visit.leaving &&
           (int32_t)MEM32(0x511fa0)<0;
}
static int direct_player_input(void){
    return fc_pad_direct() && local_player_input();
}
static int pa_results_input(void){
    return visit.live && local_player_input() &&
           MEM32(PC_PHASE)==FC_PHASE_BOARD && MEM8(PC_SAVE_MODE)==FC_MENU_ASSAULT;
}
#endif

static void summary(void) {
#if defined(FC_DESKTOP_PLAYER) && defined(FC_COMPILED_BOOT)
    if (!probe) fprintf(stderr,"frame-wait ready=%u live=%u suspended=%u\n",
                        frame_waits.on_time==FC_FRAME_WARMUP,frame_waits.live_waits,
                        frame_waits.suspensions);
#endif
    fprintf(stderr,"stats ticks=%u rendered=%u updates=%u samples=%u rng=%u entered=%llu\n",ticks,rendered,updates,samples,rng_calls,nentry);
}

/* The Windows compiler otherwise inlines recording, input and formatted
   output into the common switch. Keep those stack frames on the paths
   that use them. Small handlers can still inline. */
#if defined(__GNUC__)
#define FC_INSPECT_NOINLINE __attribute__((noinline))
#else
#define FC_INSPECT_NOINLINE
#endif

#ifdef FC_DESKTOP_PLAYER
/* RequestExit(-1) follows WM_QUIT. Only a dispatched window close
   changes the exit status and validates the recording boundary. */
static void inspect_request_exit(void) {
    if(close_dispatched && !closing && A32(0)==UINT32_MAX){
        MEM32(g_esp+4)=0;
        window_exit_reason=reader.close_posted?reader.close_reason:"window-close";
        if(!reader.close_posted)fprintf(stderr,"window close requested\n");
        if(tape_running()){
            unsigned phase=MEM32(PC_PHASE);
            tape_closed_paused=phase==FC_PHASE_PAUSE && tape_dialog_tick!=tape_tick;
            if(writer.thread && (!visit.active || !visit.live || visit.leaving || !tape_tick || tape_input ||
               (phase!=FC_PHASE_PLAY && phase!=FC_PHASE_BOARD && phase!=FC_PHASE_PAUSE)))
                SDL_AtomicSet(&writer.failed,1);
        }
    }
}

static FC_INSPECT_NOINLINE void inspect_radial(void) {
    /* Agent capture only. Keep the effect's cap, projected center,
       depth, radius and color for comparison with the native edition. */
    if(reader.file && !fc_watching() && A32(3)>=16 && A32(0))
        fprintf(stderr,"radial tick=%u cap=%u x=%d y=%d depth=%d radius=%d color=%08x bias=%u\n",
                tape_tick,A32(3),(int16_t)MEM16(A32(0)),(int16_t)MEM16(A32(0)+2),
                (int16_t)MEM16(A32(0)+4),(int)A32(4),A32(1),A32(5));
}

static FC_INSPECT_NOINLINE void inspect_publish_input(void) {
    /* Keyboard bindings have resolved. Merge physical input once before
       recording, including when the map has suspended world updates.
       Never substitute live input for a recorded action. */
    if(direct_player_input()){
        unsigned actions=0;
        if(MEM32(PC_PHASE)==FC_PHASE_PLAY){
            /* The first publication precedes visit_update(). Sample the
               controller here even if the 4 ms menu poll is still fresh.
               Pause and the tactical map stay within the same visit. */
            if(!visit.play_input){
                visit.play_input=1;
                if(!visit.live)fc_pad_begin_play();
            }
            actions=fc_pad_actions_for(FC_PAD_PLAY);
        }else if(pa_results_input())actions=fc_pad_actions_for(FC_PAD_RESULTS);
        if(actions)MEM32(pc_input_word(0))|=actions;
    }
    tape_publish();
}

static void inspect_video_unlock(void) {
    /* The first split unlock still has the previous right camera. */
    if((writer.thread || fc_watching()) && pending && (!MEM8(0x511f54) || MEM32(0x511d20)==1) &&
       MEM32(0x511f64) && MEM32(0x511f98)==1280){
        const uint8_t *pixels=hle_ptr(MEM32(0x511f64));
        if(writer.thread)tape_video(pixels,640,480,1280,16,micros()-update_us);
        else fc_watch_picture(tape_tick,pixels);
    }
}

static void inspect_loading_bar(void) {
    /* Start has drawn the mission image and empty track. Both blits
       can fall inside the host's 15 ms refresh limit, leaving the
       old menu visible through the game's 500 ms pause. Wine's
       software window also needs an event pump after the redraw.
       Leave events queued for the normal input loop. */
    if(MEM8(0x499a9c) && MEM32(0x499a7c) && !A32(0)){
        hle_screen_present();
        SDL_PumpEvents();
    }
}
#endif

static void inspect_pa_result(void) {
    /* PA Camera dismisses either result with raw=3, just like Leave.
       Retain the scoreboard discriminator before the frontend replaces it. */
    uint32_t world=MEM32(PC_SESSION);
    if(visit.active && visit.live && !visit.outcome && world &&
       MEM8(PC_SAVE_MODE)==FC_MENU_ASSAULT && MEM32(PC_PHASE)==FC_PHASE_BOARD){
        uint32_t first=MEM32(world+PC_SESSION_RESULT_A);
        uint32_t second=MEM32(world+PC_SESSION_RESULT_B);
        visit.outcome=fc_assault_won(first,second)?"pa-win":"pa-loss";
    }
}

static FC_INSPECT_NOINLINE void inspect_mission_result(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_custom_result();
#endif
    if(visit.active && MEM32(PC_SESSION)) {
        unsigned raw=MEM32(MEM32(PC_SESSION)+PC_SESSION_STATUS);
        if(!visit.outcome)
            visit.outcome=raw==FC_STATUS_SUCCESS?"success":raw==FC_STATUS_DEFEAT?"defeat":
                          raw==FC_STATUS_RETRY?"retry":raw==FC_STATUS_LEAVE?"leave":"unclassified";
        fprintf(stderr,"visit-result id=%u phase=%u raw=%u outcome=%s\n",visit.id,visit.phase,raw,visit.outcome);
        if(raw==FC_STATUS_RETRY){
            visit_close("retry");
#ifdef FC_DESKTOP_PLAYER
            if(reader.file)tape_retry(MEM8(PC_SAVE_MODE),visit.phase,&MEM8(0x4cdb00));
#endif
        }
    }
}

#ifdef FC_DESKTOP_PLAYER
static void inspect_load_failure(void) {
    /* A rejected load can re-enter setup before the first live tick.
       A scoreboard retry bypasses this boundary. Playback pins its
       input before even the first menu, so leave that pin alone. */
    if(!reader.file && fc_custom_active() && (!visit.active || !visit.live)){
        if(visit.active)visit_close("load-failed");
        fc_custom_release();
    }
}
#endif

/* Sampling, publication and world updates occur at different entries.
   The tactical map can take samples and draw with no world updates. */
static FC_INSPECT_NOINLINE void inspect_sample_input(void) {
    samples++;
    sample_us=micros();
    if(run)replay(samples);
    before_input_sample();
#ifdef FC_DESKTOP_PLAYER
    tape_clock=0;
    tape_command_input();
#endif
}

static FC_INSPECT_NOINLINE void inspect_world_update(void) {
    after_input_sample();
    updates++;
    update_us=micros();
    int loaded=visit_update();
    if(loaded) { last_present=0; pending=0; }
#ifdef FC_DESKTOP_PLAYER
    fc_dev_update();
    tape_state();
#endif
    if(run && updates%8==1) audio_point("sample");
    if(run) observe_update(loaded);
}

#ifdef FC_DESKTOP_PLAYER
/* PA interactive pads have their own method-11 callback. Tag them
   separately and retain the message path even if a purchase fails. */
static void inspect_pad_contact(void) {
    if(writer.thread && tape_pads && tape_player && A32(0) && A32(1)==tape_player &&
       MEM8(A32(0)+PC_ACTOR_CLASS)==14 && (MEM8(A32(0)+0xa0)&2) && MEM32(A32(0)+PC_ACTOR_HIT_SCRIPT))
        tape_row('E',"tick=%u kind=contact id=%u actor=%u path=pad",tape_tick,
                 MEM16(A32(0)+PC_ACTOR_NUMBER)&32767,MEM16(A32(1)+PC_ACTOR_NUMBER)&32767);
}

static void inspect_pad_queue(void) {
    if(writer.thread && tape_pads && A32(0)){
        for(unsigned j=0;j<4 && MEM8(A32(0)+PC_ACTOR_INBOX+2*j);j++)
            if(MEM16(A32(0)+PC_ACTOR_INBOX+2*j)==0x17a)
                tape_row('E',"tick=%u kind=signal id=%u stage=queued",tape_tick,
                         MEM16(A32(0)+PC_ACTOR_NUMBER)&32767);
    }
}
#endif

static FC_INSPECT_NOINLINE void inspect_marker(void) {
    if(run && A32(0)==6) marker(A32(1));
}

/* Only a matching VM call confirms the candidate. Keep the low halfword
   of the region ID in both the tape and the diagnostic log. */
static FC_INSPECT_NOINLINE void inspect_region_script(void) {
#ifdef FC_DESKTOP_PLAYER
    if(writer.thread && contact_actor==tape_player)
        tape_row('E',"tick=%u kind=contact id=%u actor=%u",tape_tick,MEM16(region+PC_REGION_ID),A32(2));
#endif
    if(run)
        fprintf(stderr,"contact %u region=%u actor=%u script=%x entity=%x\n",
                updates,MEM16(region+PC_REGION_ID),A32(2),candidate,contact_actor);
    candidate=0;
}

#undef FC_INSPECT_NOINLINE

/* Keep one address switch for ordinary play, recording and diagnostics. */
void recomp_trace_enter(uint32_t va) {
#ifdef FC_DESKTOP_PLAYER
    if(fc_wide_running()){
        return;
    }
#endif
    ring[nentry++ & 511]=va;
    switch(va){
#ifdef FC_DESKTOP_PLAYER
    case 0x00414ad0: /* PumpMessages */
        replay_window_close(0);
        break;
    case 0x0045a340: /* The main window receives WM_CLOSE, then posts WM_QUIT. */
        if(A32(1)==WM_CLOSE && A32(0)==hle_first_hwnd() &&
           (reader.close_posted || (!probe && fc_window_close_requested())))close_dispatched=1;
        break;
    case 0x0045aa70: inspect_request_exit(); break;
    case 0x00405e60:
        fc_dev_reset();
        if(!tape_running() && !reader.finished && (reader.file || tape_enabled) &&
           (!fc_custom_active() || MEM8(PC_SAVE_PLAYERS)==1))tape_begin();
        break;
    case 0x00405cb0: fc_scene_map(1);break;
    case 0x00453260: fc_scene_map(0);break;
    case 0x004271c0: inspect_radial(); break;
    case 0x0043ff20: tape_seed(); break;
    case 0x00406a30: tape_clock=tape_running(); break;
    case 0x004130f0:
        if(reader.file && tape_clock)MEM32(0x511e4c)=MEM32(0x511ee4)-8;
        break;
    case 0x0043b310: inspect_publish_input(); break;
    case 0x00414f50: inspect_video_unlock(); break;
    case 0x00409bf0:
        /* Button 6 calls the movie player only for the zero event. */
        if(!A32(1)) fc_help_requested(MEM8(PC_SAVE_MODE)==FC_MENU_CAMPAIGN);
        break;
    case 0x0040ca00: inspect_loading_bar(); break;
    case 0x004329f0: {
        extern void fc_effects_level(int);
        fc_effects_level((int)A32(0));
        break;
    }
#endif
    case 0x00464020: case 0x0047a00c:
        fprintf(stderr,"translation-review address=%08x visit=%u tick=%u\n",va,visit.id,updates);
        break;
    case 0x004080a0: inspect_pa_result(); break;
    case 0x00406630:
        if(visit.active) visit.phase=MEM32(PC_PHASE);
        break;
    case 0x00409630: inspect_mission_result(); break;
#ifdef FC_DESKTOP_PLAYER
    case 0x0040bd00: inspect_load_failure(); break;
#endif
    case 0x0040b250:
        if(visit.active && visit.live) {
            visit_close(visit.leaving?"leave":visit.outcome?visit.outcome:"frontend");
            visit_snapshot("menu");
        }
        break;
    case 0x00416470: hle_yield(); break;
    case 0x0045b1c0:
        fprintf(stderr,"renderer 565=%d\n",MEM8(0x511ee0));
        if(!MEM8(0x511ee0)) hle_fatal("unexpected software pixel format");
        break;
    case 0x00446600: inspect_sample_input(); break;
    case 0x0043fe30: rng_calls++; break;
    case 0x0044fd20: inspect_world_update(); break;
    case 0x0040cc30:
        rendered++;
        draw_us=micros();
        pending=1;
#ifdef FC_DESKTOP_PLAYER
        /* Bookmarks count published inputs. The tactical map consumes
           inputs and draws pictures while world updates are suspended. */
        fc_scene_draw(A32(0),reader.file && tape_running()?tape_tick:updates);
#endif
        break;
    case 0x00415130: ticks++; if (ticks<=4||ticks%500==0)summary(); break;
    case 0x00424e60:
        if(run && A32(0)==6 && updates%4==1 && MEM8(A32(1)+PC_ACTOR_CLASS)==5) actor("unit",A32(1));
        break;
    case 0x00430e70: inspect_marker(); break;
#ifdef FC_DESKTOP_PLAYER
    case 0x0041f810: inspect_pad_contact(); break;
    case 0x0043b3a0:
        if(writer.thread && tape_pads && A32(1)==122 && A32(2)==1)
            tape_row('E',"tick=%u kind=signal id=%u stage=request",tape_tick,A32(0));
        break;
    case 0x0041f770: inspect_pad_queue(); break;
#endif
    case 0x00420150:
        if(run
#ifdef FC_DESKTOP_PLAYER
           || writer.thread
#endif
        ) {
            region=A32(0);
            candidate=MEM32(region+PC_REGION_SCRIPT);
            contact_actor=A32(1);
        }
        break;
    case 0x00457550:
        if(candidate && candidate==A32(0)) inspect_region_script();
        break;
    }
}
