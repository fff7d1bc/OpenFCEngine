/* Boot, the replay reader and the frame callback share one live session.
   Include this implementation once, from boot.c. Auxiliary widescreen
   passes may call the same game functions to draw a model, but must never
   sample input, step the recording or produce another presentation. */
static unsigned ticks, rendered, updates, samples, rng_calls;
static unsigned pending_update, pending_gate, pending_age;
static unsigned long long nentry;
#include "play_session.h"
#include "play_refresh.h"
static FcPlayRefresh play_refresh;
#include "diagnostics/missions.h"
#include "diagnostics/observe.h"
#include "diagnostics/measure.h"
#include "session_input.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/missions/rewrite_region_layout.h"
#ifdef FC_DESKTOP_PLAYER
#include "window_close.h"
#include "platform/rewrite_display_layout.h"
#include "rendering/view/rewrite_view_layout.h"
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
/* The viewer runs its own recorded camera choices. In particular a viewer
   launched with Remember Last must neither inherit nor save those choices. */
static fc_camera_options live_cameras[2];
fc_camera_options fc_camera_get(unsigned player){
    if(player>=2)return fc_camera_defaults();
    if(reader.file)return reader.cameras[player];
    return live_cameras[player].cycle?live_cameras[player]:fc_camera_defaults();
}
void fc_camera_set(unsigned player,fc_camera_options options){
    if(reader.file || player>=2 || !fc_camera_valid(options))return;
    if(writer.thread && !fc_camera_equal(fc_camera_get(player),options))
        tape_camera_edits=1;
    live_cameras[player]=options;
}
void fc_camera_remember(unsigned player,unsigned mode){
    if(player>=2 || mode>=FC_CAMERA_COUNT || fc_wide_running())return;
    fc_camera_options *options=reader.file?&reader.cameras[player]:&live_cameras[player];
    if(options->start==FC_CAMERA_REMEMBER)options->last=(uint8_t)mode;
}

void fc_session_pump(void){
    if(fc_wide_running())return;
    replay_window_close(0);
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
    play_refresh=(FcPlayRefresh){0};
    if(run)replay(samples);
    before_input_sample();
    tape_clock=0;
    tape_command_input();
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
    if(active)play_refresh.tactical=1;
    fc_scene_map(active);
}

/* The serial advances once per frame. The camera index can change
   between two draws and has another meaning outside split play. */
enum { PC_FRAME_SERIAL=0x511f40, PC_CAMERA_INDEX=0x511d20 };
unsigned fc_session_current_phase(void){return MEM32(PC_PHASE);}
unsigned fc_session_camera_count(void){
    if(fc_session_current_phase()!=FC_PHASE_PLAY)return 0;
    if(!MEM8(PC_SPLIT))return 1;
    return MEM32(PC_PLAYER_COUNT)==2?2:0;
}

/* Restrict packet reads to image data and committed heap spans. Cache
   accessible pages for one synchronous submission under the game lock. */
static const uint8_t *read_packet(void *context,uint32_t va,size_t n){
    if(!n || n>1024*1024 || va>0x7effffffu-n ||
       !((va>=0x400000 && va+n<=0x520000)|| va>=0x10000000))return NULL;
    const uint8_t *p=hle_ptr(va);
    return winport_readable(context,p,n)?p:NULL;
}
static void submit_camera(uint32_t head,unsigned tick){
    static winport_read_cache pages;
    unsigned cameras=fc_scene_capturing()?fc_session_camera_count():0;
    if(!cameras || MEM32(PC_DISPLAY_BACK_PITCH)!=1280 || !MEM8(PC_DISPLAY_RGB565)){
        fc_scene_draw(NULL,tick);
        return;
    }
    pages.count=0;
    FcSceneList list={.read=read_packet,.context=&pages,.head=head,
        .serial=MEM32(PC_FRAME_SERIAL),.cameras=cameras,
        .index=cameras==2?MEM32(PC_CAMERA_INDEX):0};
    fc_scene_draw(&list,tick);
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
    play_refresh.requested=0;
    /* Bookmarks count published inputs even while the map suspends the world. */
    submit_camera(head,reader.file && tape_running()?tape_tick:updates);
    scene_us=micros();
}

void fc_session_unlock(void){
    if(fc_wide_running() || !pending)return;
    unlock_us=micros();
    uint32_t back=MEM32(PC_DISPLAY_BACK_BITS);
    if(!back || MEM32(PC_DISPLAY_BACK_PITCH)!=1280)return;
    int split=MEM8(PC_SPLIT);
    unsigned view=MEM32(PC_CAMERA_INDEX);
    fc_play_unlock(&play_refresh,split,view);
    /* The first split unlock still has the previous right camera. */
    if((!split || view==1) && (writer.thread || fc_watching() || fc_scene_compare_pending())){
        const uint8_t *pixels=hle_ptr(back);
        /* fc_watch_picture can enter the pause menu before returning. */
        if(fc_scene_compare_pending())fc_scene_compare_hold(pixels,MEM32(PC_FRAME_SERIAL));
        if(writer.thread)tape_video(pixels,640,480,1280,16,micros()-update_us);
        else if(fc_watching())fc_watch_picture(tape_tick,pixels);
    }
}

void fc_session_present(void){
    if(fc_wide_running())return;
    /* A camera draw can be followed by Pause instead of a display copy.
       Only the game's explicit present request releases a completed pair. */
    play_refresh.requested=pending && !probe && session_local_play() &&
        visit.has_update && visit.update_sample==samples &&
        !fc_panel_active() && fc_scene_play_ready(updates);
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
    fc_preferences_return_to_menu();
}

void fc_session_wait_for_resource(void){
    if(fc_wide_running())return;
    hle_yield();
}

void fc_session_check_pixel_format(void){
    if(fc_wide_running())return;
    fprintf(stderr,"renderer 565=%d\n",MEM8(PC_DISPLAY_RGB565));
    if(!MEM8(PC_DISPLAY_RGB565)) hle_fatal("unexpected software pixel format");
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
