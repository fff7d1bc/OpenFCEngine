/* Application startup, front end, mission loop and shutdown. */
#include "platform/rewrite_display_layout.h"
#include "ui/rewrite_menu_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "resources/game_pool.h"
#include "audio/game_audio.h"
#include "platform/display.h"
#include "resources/bitmap.h"
#include "input/keyboard_actions.h"
#include "rewrite_windowsvc.h"
#include "platform/records.h"
#include "platform/player_exit.h"
#include "platform/game_window.h"
#include "video/movie.h"
#include "rendering/software/submit.h"
#include "rewrite_startupsvc.h"
#include "native_startupsvc.h"
#include "rewrite_display.h"
#include "gameplay/missions/mission_run.h"
#include "ui/rewrite_configsvc.h"
#include "resources/archive_reader.h"
#include "ui/local_play.h"
#include "ui/menu.h"
#include "core/startup/native_initial_labels.h"
#include <stdio.h>

enum {
    SU_DEFAULT_ARCHIVE=0x48c91c,
    SU_STARTED=0x4c987c, SU_DEVICE_DEFAULT=0x511f94
};

static int su_resources(void) {
    fc_local_names(fc_game_pointer(FC_LOCAL_NAMES),fc_game_pointer(FC_LOCAL_LABELS));
    fc_set_u32(FC_LOCAL_ROLE,UINT32_MAX);
    memcpy(fc_game_pointer(PC_MENU_PATH),fc_game_pointer(SU_DEFAULT_ARCHIVE),5);
    fc_reader_start();
    fc_game_begin();
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u32(PC_SESSION,fc_game_allocate(244));
    fc_set_u32(PC_SCRIPT_USERS,fc_game_allocate(400));
    fc_set_u32(PC_SCRIPT_TIMERS,fc_game_allocate(128));
    fc_set_u32(PC_SCRIPT_SAMPLES,fc_game_allocate(128));
    fc_set_u8(PC_DISPLAY_DEBUG_TEXT,1);
    if (fc_get_u32(PC_SESSION) && fc_get_u32(PC_SCRIPT_USERS) &&
        fc_get_u32(PC_SCRIPT_TIMERS) && fc_get_u32(PC_SCRIPT_SAMPLES)) {
        if (fc_arena_begin()) return 1;
    }
    fputs(FC_GEOMETRY_CONSOLE,stdout);
    return 0;
}

static int su_launch(void) {
    fc_set_u32(SU_DEVICE_DEFAULT,2);
    fc_config_load_preferences();
    fc_config_load_bindings();
    /* The desktop player always starts with the software display. */
    fc_select_software_display();
    fc_install_set_recovery(1);
    uint32_t mode=fc_get_u32(PC_DISPLAY_RENDERER);
    if (su_positive(mode,0)) fc_set_u8(PC_MENU_RESTORE,1);
    fc_set_u32(PC_DISPLAY_WIDTH,SU_WIDTH);
    fc_set_u32(PC_DISPLAY_HEIGHT,SU_HEIGHT);
    fc_main_window_init(SU_WIDTH,SU_HEIGHT);
    if (fc_display_start()) return 0;
    fc_display_pick_resolution();
    fc_opening_picture(3000);
    uint32_t splash=fc_get_u32(PC_MENU_CARD);
    if (splash) fc_bitmap_release(splash);
    fc_set_u32(PC_MENU_CARD,0);
    fc_window_invalidate();
    fc_packet_setup();
    fc_session_defaults();
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_OPTION_ONE,0);
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_PLAYERS,1);
    fc_game_audio_begin();
    fc_reset_shortcuts();
    fc_menu_init();
    fc_display_fill(0);
    fc_movie_request("ea_logo.mpg",0,SU_MOVIE_OFFSET,SU_WIDTH,SU_MOVIE_HEIGHT);
    return 1;
}

static int su_frontend(void) {
    fc_movie_request("intro.mpg",0,SU_MOVIE_OFFSET,SU_WIDTH,SU_MOVIE_HEIGHT);
    if (fc_menu_run()==5) return 0;
    fc_set_u8(SU_STARTED,1);
    return 1;
}

static void su_missions(void) {
    while (fc_get_u8(PC_MENU_RUNNING)) {
        if (fc_get_u8(PC_MENU_PATH)) fc_run_mission(PC_MENU_PATH);
        if (!fc_menu_mission_result()) {
            /* Replay can clear the queued archive during a PA reload. */
            uint8_t pending=fc_get_u8(PC_MENU_PATH);
            if (su_archive_retry(0,pending,0)) continue;
        }
        fc_set_u32(PC_PHASE,0);
        if (fc_menu_run()==5) fc_set_u8(PC_MENU_RUNNING,0);
    }
}

static void su_close(void) {
    fc_set_u32(PC_PHASE,5);
    fc_set_u8(PC_MENU_ACTIVE,1);
    uint8_t current=fc_get_u8(PC_MENU_RESTORE),saved=fc_get_u8(PC_DISPLAY_FULL);
    int same=fc_get_u32(PC_DISPLAY_WIDTH)==SU_WIDTH && fc_get_u32(PC_DISPLAY_HEIGHT)==SU_HEIGHT;
    if (!same || current!=saved) fc_display_setup(SU_WIDTH,SU_HEIGHT,same?current:saved,1);
    fc_display_fill(0);
    fc_movie_request("credits.mpg",0,SU_MOVIE_OFFSET,SU_WIDTH,SU_MOVIE_HEIGHT);
    fc_set_u32(PC_DISPLAY_CLOSING,1);
}

/* Normal completion returns to the player. A nested quit or launch error
   reaches the same player hook through fc_exit_player. */
static int su_finish(uint32_t code) {
    fc_game_cleanup();
    fprintf(stderr,"player exit code=%u\n",(unsigned)code);
    return (int32_t)code;
}

void fc_game_exit(uint32_t code) {
    fc_exit_player(su_finish(code));
}

int fc_game_run(void) {
    fc_set_u8(PC_DISPLAY_GLIDE,0);
    if (su_resources() && su_launch() && su_frontend()) su_missions();
    su_close();
    return su_finish(0);
}
