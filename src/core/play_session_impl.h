/* Boot, the replay reader and the frame callback share one live session.
   Include this implementation once, from boot.c. Auxiliary widescreen
   passes may call the same game functions to draw a model, but must never
   sample input, step the recording or produce another presentation. */
static unsigned ticks, rendered, updates, samples, rng_calls;
static unsigned pending_update, pending_gate, pending_age;
static unsigned long long nentry;
#include "play_session.h"
#include "diagnostics/missions.h"
#include "input/escape.h"
#include "diagnostics/observe.h"
#include "diagnostics/measure.h"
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

#ifdef FC_DESKTOP_PLAYER
void fc_session_pump(void){
    if(fc_wide_running())return;
    replay_window_close(0);
}

void fc_session_window_message(uint32_t window,uint32_t message){
    if(fc_wide_running())return;
    /* The main window receives WM_CLOSE, then posts WM_QUIT. */
    if(message==WM_CLOSE && window==hle_first_hwnd() &&
       (reader.close_posted || (!probe && fc_window_close_requested())))close_dispatched=1;
}

/* RequestExit(-1) follows WM_QUIT. Only a dispatched window close
   changes the exit status and validates the recording boundary. */
void fc_session_request_exit(void){
    if(fc_wide_running())return;
    if(close_dispatched && !closing && A32(0)==UINT32_MAX){
        MEM32(g_esp+4)=0;
        window_exit_reason=reader.close_posted?reader.close_reason:"window-close";
        if(!reader.close_posted)fprintf(stderr,"window close requested\n");
        if(tape_running()){
            unsigned phase=MEM32(PC_PHASE);
            tape_closed_paused=phase==FC_PHASE_PAUSE && tape_dialog_tick!=tape_tick;
            if(writer.thread && (!visit.active || !visit.live || visit.leaving || !tape_tick || tape_input ||
               (phase!=FC_PHASE_PLAY && phase!=FC_PHASE_BOARD && phase!=FC_PHASE_PAUSE)))
                SDL_SetAtomicInt(&writer.failed,1);
        }
    }
}

void fc_session_start(void){
    if(fc_wide_running())return;
    fc_dev_reset();
    if(!tape_running() && !reader.finished && (reader.file || tape_enabled) &&
       (!fc_custom_active() || MEM8(PC_SAVE_PLAYERS)==1))tape_begin();
}

void fc_session_seed(void){
    if(fc_wide_running())return;
    tape_seed();
}

/* The clock read precedes the keyboard sample. The tactical map can take
   additional input samples and publish two players without a world step. */
void fc_session_tick(void){
    if(fc_wide_running())return;
    tape_clock=tape_running();
}

void fc_session_clock(void){
    if(fc_wide_running())return;
    if(reader.file && tape_clock)MEM32(0x511e4c)=MEM32(0x511ee4)-8;
}

void fc_session_sample_input(void){
    if(fc_wide_running())return;
    samples++;
    sample_us=micros();
    if(run)replay(samples);
    before_input_sample();
    tape_clock=0;
    tape_command_input();
}

void fc_session_publish_input(void){
    if(fc_wide_running())return;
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

/* This is after the actor update, at the beginning of contact preparation.
   Visits, developer commands and replay observations use this same tick. */
void fc_session_world_update(void){
    if(fc_wide_running())return;
    after_input_sample();
    updates++;
    update_us=micros();
    int loaded=visit_update();
    if(loaded) { last_present=0; pending=0; }
    fc_dev_update();
    tape_state();
    if(run && updates%8==1) audio_point("sample");
    if(run) observe_update(loaded);
}

void fc_session_map(int active){
    if(fc_wide_running())return;
    fc_scene_map(active);
}

void fc_session_draw(uint32_t head){
    if(fc_wide_running())return;
    rendered++;
    draw_us=micros();
    if(run){
        if(pending && pending_update!=updates && visit.active && visit.live)
            fprintf(stderr,"frame_pending visit=%u tick=%u previous=%u gate_ms=%u age_ms=%u\n",
                    visit.id,updates,pending_update,pending_gate,pending_age);
        pending_update=updates;
        pending_gate=pending_age=0;
    }
    pending=1;
    /* Bookmarks count published inputs even while the map suspends the world. */
    fc_scene_draw(head,reader.file && tape_running()?tape_tick:updates);
}

void fc_session_unlock(void){
    if(fc_wide_running())return;
    /* The first split unlock still has the previous right camera. */
    if((writer.thread || fc_watching()) && pending && (!MEM8(0x511f54) || MEM32(0x511d20)==1) &&
       MEM32(0x511f64) && MEM32(0x511f98)==1280){
        const uint8_t *pixels=hle_ptr(MEM32(0x511f64));
        if(writer.thread)tape_video(pixels,640,480,1280,16,micros()-update_us);
        else fc_watch_picture(tape_tick,pixels);
    }
}

void fc_session_present(void){
    if(fc_wide_running())return;
    if(++ticks<=4 || ticks%500==0)summary();
}

void fc_session_help(uint32_t event){
    if(fc_wide_running())return;
    /* Help invokes the movie only on the zero event. */
    if(!event)fc_help_requested(MEM8(PC_SAVE_MODE)==FC_MENU_CAMPAIGN);
}

void fc_session_loading_bar(uint32_t value){
    if(fc_wide_running())return;
    /* Start has drawn the mission image and empty track. Both blits
       can fall inside the host's 15 ms refresh limit, leaving the
       old menu visible through the game's 500 ms pause. Wine's
       software window also needs an event pump after the redraw.
       Leave events queued for the normal input loop. */
    if(MEM8(0x499a9c) && MEM32(0x499a7c) && !value){
        hle_screen_present();
        SDL_PumpEvents();
    }
}

void fc_session_effects(int value){
    if(fc_wide_running())return;
    extern void fc_effects_level(int);
    fc_effects_level(value);
}

void fc_session_speech_buffer(uint32_t buffer){
    if(fc_wide_running())return;
    extern void fc_audio_speech_buffer(uint32_t);
    fc_audio_speech_buffer(buffer);
}

void fc_session_pa_result(void){
    if(fc_wide_running())return;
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

void fc_session_phase(void){
    if(fc_wide_running())return;
    if(visit.active)visit.phase=MEM32(PC_PHASE);
}

void fc_session_mission_result(void){
    if(fc_wide_running())return;
    fc_custom_result();
    if(visit.active && MEM32(PC_SESSION)) {
        unsigned raw=MEM32(MEM32(PC_SESSION)+PC_SESSION_STATUS);
        if(!visit.outcome)
            visit.outcome=raw==FC_STATUS_SUCCESS?"success":raw==FC_STATUS_DEFEAT?"defeat":
                          raw==FC_STATUS_RETRY?"retry":raw==FC_STATUS_LEAVE?"leave":"unclassified";
        fprintf(stderr,"visit-result id=%u phase=%u raw=%u outcome=%s\n",visit.id,visit.phase,raw,visit.outcome);
        if(raw==FC_STATUS_RETRY){
            visit_close("retry");
            if(reader.file)tape_retry(MEM8(PC_SAVE_MODE),visit.phase,&MEM8(0x4cdb00));
        }
    }
}

void fc_session_load_failure(void){
    if(fc_wide_running())return;
    /* A rejected load can re-enter setup before the first live tick.
       A scoreboard retry bypasses this boundary. Playback pins its
       input before even the first menu, so leave that pin alone. */
    if(!reader.file && fc_custom_active() && (!visit.active || !visit.live)){
        if(visit.active)visit_close("load-failed");
        fc_custom_release();
    }
}

void fc_session_return_to_menu(void){
    if(fc_wide_running())return;
    if(visit.active && visit.live) {
        visit_close(visit.leaving?"leave":visit.outcome?visit.outcome:"frontend");
        visit_snapshot("menu");
    }
}

void fc_session_wait_for_resource(void){
    if(fc_wide_running())return;
    hle_yield();
}

void fc_session_check_pixel_format(void){
    if(fc_wide_running())return;
    fprintf(stderr,"renderer 565=%d\n",MEM8(0x511ee0));
    if(!MEM8(0x511ee0)) hle_fatal("unexpected software pixel format");
}

/* A PA device can accept a contact without completing a purchase.
   Record the request and its queue insertion as distinct events. */
void fc_session_pad_contact(uint32_t device,uint32_t actor){
    if(fc_wide_running())return;
    if(writer.thread && tape_pads && tape_player && device && actor==tape_player &&
       MEM8(device+PC_ACTOR_CLASS)==14 && (MEM8(device+0xa0)&2) && MEM32(device+PC_ACTOR_HIT_SCRIPT))
        tape_row('E',"tick=%u kind=contact id=%u actor=%u path=pad",tape_tick,
                 MEM16(device+PC_ACTOR_NUMBER)&32767,MEM16(actor+PC_ACTOR_NUMBER)&32767);
}

void fc_session_signal(uint32_t number,uint32_t message,uint32_t value){
    if(fc_wide_running())return;
    if(writer.thread && tape_pads && message==122 && value==1)
        tape_row('E',"tick=%u kind=signal id=%u stage=request",tape_tick,number);
}

void fc_session_pad_queue(uint32_t actor){
    if(fc_wide_running())return;
    if(writer.thread && tape_pads && actor){
        for(unsigned j=0;j<4 && MEM8(actor+PC_ACTOR_INBOX+2*j);j++)
            if(MEM16(actor+PC_ACTOR_INBOX+2*j)==0x17a)
                tape_row('E',"tick=%u kind=signal id=%u stage=queued",tape_tick,
                         MEM16(actor+PC_ACTOR_NUMBER)&32767);
    }
}

void fc_session_region(uint32_t address,uint32_t actor){
    if(fc_wide_running())return;
    if(run || writer.thread){
        region=address;
        candidate=MEM32(region+PC_REGION_SCRIPT);
        contact_actor=actor;
    }
}

/* A region contact is confirmed by its own script running. */
void fc_session_region_script(uint32_t script,uint32_t actor){
    if(fc_wide_running())return;
    if(!candidate || candidate!=script)return;
    if(writer.thread && contact_actor==tape_player)
        tape_row('E',"tick=%u kind=contact id=%u actor=%u",tape_tick,MEM16(region+PC_REGION_ID),actor);
    if(run)
        fprintf(stderr,"contact %u region=%u actor=%u script=%x entity=%x\n",
                updates,MEM16(region+PC_REGION_ID),actor,candidate,contact_actor);
    candidate=0;
}
#endif
