#include "gameplay/missions/native_progression.h"
#include "gameplay/rewrite_session_layout.h"
#include "resources/game_stream.h"
#include "input/desktop_events.h"
#include "platform/player_exit.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <SDL3/SDL.h>
#include "platform/fc_screen.h"
#include <SDL3/SDL_main.h>
#include "platform/records.h"
#include "ui/install_settings.h"
#ifdef FC_DESKTOP_PLAYER
#include "platform/game_window.h"
#else
static SDL_Window *fc_game_window(void){return fc_screen_window();}
#endif
#include "app_title.h"

static unsigned frames, polls, start;
static int closing, probe, window_probe;
#ifdef FC_DESKTOP_PLAYER
#include "ui/frontend.h"
#include "live_report.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "rendering/opengl/appearance.h"
#include "rendering/scene.h"
#include "rendering/opengl/wide.h"
#include "input/pad.h"
#include "maps/custom.h"
#include "platform/window_mode.h"
#include "replay/replay_session.h"
int desktop_init(int,char [65]);
#include "platform/rewrite_startupsvc.h"
int fc_compiled_boot(void);
#endif
#include "input/drive.h"
#include "replay/tape.h"
#include "core/play_session_impl.h"
#include "ui/dialog.h"
#ifdef FC_DESKTOP_PLAYER
#include "ui/mainmenu.h"
#include "audio/audio_device.h"

static int quick_setup;
static int original_play(void){
    return fc_get_u32(PC_PHASE)==FC_PHASE_PLAY && !fc_scene_active() && !fc_panel_active();
}
static int present_game(int w,int h,int output_w,int output_h){
    quick_setup=0;
    if(w!=640 || h!=480 || fc_panel_active()){
        fc_output_break(&visit.output);
        return 0;
    }
    quick_setup=fc_scene_setup(fc_mainmenu_active()) && fc_mainmenu_fits(output_w,output_h);
    FcOutputTiming *t=&visit.output;
    unsigned image,begin=t->armed && t->frame.hd?micros():0;
    int handled=fc_scene_present(output_w,output_h,&image);
    if(t->armed && t->frame.hd)fc_output_return(t,image,begin,micros());
    return handled;
}

static void present_pixels(SDL_Renderer *renderer){
    FcOutputTiming *t=&visit.output;
    unsigned begin=t->armed?micros():0;
    int shown=SDL_RenderPresent(renderer);
    if(t->armed)fc_output_return(t,shown?t->frame.update:0,begin,micros());
}

/* Both checks use time since the last presentation, including wraparound.
   A flip is explicit. Idle pumps may repaint unchanged pixels much later. */
static int defer_refresh(int flip,int unchanged,Uint32 elapsed){
    unsigned limit=unchanged?250:15;
    if(flip || elapsed>=limit)return 0;
    /* The primary write and the following pump can both consult this
       rule before frame() consumes pending. Leave idle repaints alone. */
    if(pending && fc_play_refresh_due(play_refresh,unchanged))return 0;
    if(quick_setup && fc_mainmenu_refresh_due(fc_game_window(),elapsed))return 0;
    if(run && pending && !pending_gate){
        pending_gate=limit;
        pending_age=elapsed;
    }
    return 1;
}

static void close_player(void){
    SDL_RemoveEventWatch(watch_focus,NULL);
    fc_audio_shutdown();
    fc_display_close();
    fc_scene_close();
    fc_wide_close();
    fc_pad_shutdown();
    fc_custom_leave();
    fc_bind_game_window(NULL);
    fc_screen_close();
}
#endif

static void finished(int code) {
    const char *reason="exit";
#ifdef FC_DESKTOP_PLAYER
    if(!code && window_exit_reason)reason=window_exit_reason;
    /* A failed process or a probe timeout can still run the exit hook.
       Keep the accepted prefix without writing a replayable footer. */
    else if(writer.thread)SDL_SetAtomicInt(&writer.failed,1);
#endif
    visit_close(reason);
#ifdef FC_DESKTOP_PLAYER
    if(fc_watching()){
        if(!reader.finished)fc_watch_finish(0);
        if(reader.file)fclose(reader.file);
        reader.file=NULL;
    }
#endif
#ifdef FC_DESKTOP_PLAYER
    close_player();
#endif
    summary();
    fc_game_storage_end();
    fprintf(stderr, "exit=%d elapsed=%u frames=%u polls=%u close=%d\n",code,(Uint32)SDL_GetTicks()-start,frames,polls,closing);
}
_Noreturn void fc_exit_player(int code) {
    finished(code);
    exit(code);
}

_Noreturn void fc_player_fatal(const char *format,...) {
    va_list args;
    va_start(args,format);
    fputs("Fatal player error: ",stderr);
    vfprintf(stderr,format,args);
    va_end(args);
    fputc('\n',stderr);
    fflush(stderr);
    abort();
}

static void poll(void){
    polls++;
#ifdef FC_DESKTOP_PLAYER
    session_poll_input();
    if(fc_watching()){
        /* FC_PAD_OFF services hotplug but cannot feed the recorded game.
           Only the viewer handles physical keys and controller presses. */
        fc_watch_poll(tape_tick);
        tape_drive((Uint32)SDL_GetTicks()-start);
        return;
    }
#endif
    if (!probe) return;
    unsigned t=(Uint32)SDL_GetTicks()-start;
#ifdef FC_DESKTOP_PLAYER
    if(reader.file)tape_drive(t);
    else
#endif
    drive(t);
    if (!closing && t>stop && fc_desktop_active()) {
        fprintf(stderr,"closing via WM_CLOSE\n");
        closing=1;
        fc_post_close();
    }
}
#ifdef FC_DESKTOP_PLAYER
/* Modal input belongs to the panel, including for probes. Avoid pumping
   game events recursively or waiting past the probe deadline. */
static int modal_drive(void) {
    unsigned ms=(Uint32)SDL_GetTicks()-start;
    if(ms>stop) { fprintf(stderr,"modal deadline expired\n"); return 0; }
    drive(ms);
    return 1;
}
#endif
static void frame(const uint8_t *px,int w,int h,int pitch,int bpp){
#ifdef FC_DESKTOP_PLAYER
    int playable=pending && session_local_play() &&
                 px && w==640 && h==480 && bpp==16 && pitch>=1280;
    unsigned previous=visit.last;
    int world=playable && visit.has_update && visit.update_sample==samples;
#endif
    timing();
#ifdef FC_DESKTOP_PLAYER
    int classic=!fc_scene_active();
    measure_output(playable,world,classic,previous);
    if(classic)fc_panel_game_frame(px,w,h,pitch,bpp);
    if(playable){
        const char *recording=fc_record_status()==1 && tape_tick?writer.path:NULL;
        fc_report_sample s={.tick=recording?tape_tick:0,.update=updates,.clock=fc_get_u32(PC_MISSION_CLOCK),
            .delta=fc_get_u32(PC_MISSION_DELTA),.gap_us=previous?visit.last-previous:0,
            .update_draw_us=visit.frame_update_draw_us,.draw_submit_us=visit.last-draw_us,
            .media_id=fc_get_u32(PC_RADIO_STREAM),.media_origin=fc_stream_frame_start(),.media_flags=fc_stream_flags()};
        const uint8_t *adjusted=classic?fc_panel_software_picture():NULL;
        fc_report_submit(s,adjusted?adjusted:px,adjusted?1280:pitch,probe?run:NULL,tape_exe,recording);
    }
#endif
    capture(px,w,h,pitch,bpp);
    if (++frames<5 || frames%500==0) fprintf(stderr,"frame %u %dx%d pitch=%d bpp=%d elapsed=%u\n",frames,w,h,pitch,bpp,(Uint32)SDL_GetTicks()-start);
}
int main(int argc, char **argv){
    setbuf(stderr,NULL);
    probe=argc==2 && !strcmp(argv[1],"--probe");
    int watch=0;
#ifdef FC_DESKTOP_PLAYER
    watch=argc==3 && !strcmp(argv[1],"--watch");
    const char *replay_path=(argc==3 || argc==4) && !strcmp(argv[1],"--replay")?argv[2]:NULL;
    if(replay_path && argc==4)tape_follow=argv[3];
    if(replay_path)probe=1;
#endif
    if (argc>1 && !probe && !watch) return 64;
#ifdef FC_DESKTOP_PLAYER
    if(!desktop_init(probe,tape_exe)) return 66;
    if(replay_path && !tape_read_header(replay_path)){fprintf(stderr,"invalid or incomplete replay\n");return 65;}
    /* Only check the initial stream. A linked run opens its second
       recording during the in-game Lax1 -> Lax2 transition. */
    if(replay_path && fc_archive_requires_previous(reader.archive)){
        fprintf(stderr,"LAX Part 2 requires playback from Part 1\n");
        fclose(reader.file);
        return 65;
    }
    /* A viewer is a normal visible player with a read-only input stream.
       Lax2 alone cannot recreate the transition from Lax1. */
    if(watch && (!tape_read_stream(fc_watch_open(argv[2]),fc_watch_index()) ||
                 fc_archive_requires_previous(reader.archive) ||
                 !fc_watch_validate(reader.archive,reader.sha,reader.custom,reader.progress))){
        fprintf(stderr,"replay viewing unavailable\n");
        if(reader.file)fclose(reader.file);
        fc_watch_finish(0);
        return 65;
    }
    if(reader.file && !fc_custom_replay(reader.archive,reader.sha,reader.custom,fc_watch_custom_bytes())){
        fclose(reader.file);
        if(watch)fc_watch_finish(0);
        return 65;
    }
    tape_policy=tape_enabled=probe && getenv("FC_RECORD") && !strcmp(getenv("FC_RECORD"),"1");
#else
    if(!probe) return 64;
#endif
    fprintf(stderr,"OpenFCEngine. probe=%d, software RGB565.\n",probe);
    SDL_SetMainReady();
#ifdef _WIN32
    int wine=fc_pad_prepare_drivers();
    fprintf(stderr,"controller platform=%s wgi=%d\n",wine?"wine":"windows",
            (int)SDL_GetHintBoolean(SDL_HINT_JOYSTICK_WGI,false));
#endif
    start=SDL_GetTicks();
    if (probe) {
        configure();
#ifdef FC_DESKTOP_PLAYER
        if(reader.file){if(!run)run=".";stop=4u*3600000u;}
#endif
        if (!run) return 64;
        window_probe=getenv("WINDOW_PROBE")!=NULL;
    }
#ifndef FC_DESKTOP_PLAYER
    if(getenv("DEBUG")) alarm(atoi(getenv("DEBUG")));
#endif
    fc_screen_player.cursor=cursor;
    fc_screen_player.poll=poll;
    fc_screen_player.frame=frame;
#ifdef FC_DESKTOP_PLAYER
    if(probe) fc_audio_instrument();
    int panel_test=probe && window_probe && getenv("MENU_TEST");
    fc_register_ui(watch || (probe && !panel_test),probe?modal_drive:NULL,panel_test && interval?run:NULL);
    fc_video_start(probe,run);
#endif
    fc_install_reset();
#if defined(FC_DESKTOP_PLAYER) && defined(FC_HAS_SDL_GPU)
    fc_screen_player.accept_renderer=fc_scene_accept_renderer;
#endif
    if (fc_screen_open(FC_PC_APP_BUILD_TITLE,probe && !window_probe)!=0) return 65;
#ifdef FC_DESKTOP_PLAYER
    fc_bind_game_window(probe && !window_probe?NULL:fc_screen_window());
    fc_screen_player.defer=defer_refresh;
    fc_screen_player.original_play=original_play;
    fc_screen_player.software_picture=fc_panel_software_picture;
    fc_screen_player.modal=fc_mainmenu_modal;
    fc_screen_player.scene=present_game;
    fc_screen_player.show=present_pixels;
    /* Automated captures must not inherit or publish a player's cache. */
    fc_scene_open(probe?NULL:tape_exe);
    fc_display_restore();
    if(!probe || window_probe) {
        int pad=fc_pad_init(fc_game_window());
        if(pad) fprintf(stderr,"controller enabled=%d connected=%d\n",pad>0,fc_pad_connected());
    }
#endif
    if(!fc_compiled_boot()){fprintf(stderr,"compiled startup failed\n");close_player();return 66;}
#ifdef FC_DESKTOP_PLAYER
    SDL_AddEventWatch(watch_focus,NULL);
    fc_screen_player.input_filter=host_input;
#endif
    int rc=fc_game_run();
    finished(rc);
    return rc;
}
