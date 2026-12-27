/* The SDL presenter owns the window. The session consumes logical
   menu events after sampling input, before updating the game. */
#include "gameplay/rewrite_session_layout.h"
#include "platform/rewrite_display_layout.h"
#include "ui/rewrite_menu_layout.h"
#include "resources/game_pool.h"
#include "audio/game_audio.h"
#include "input/desktop_events.h"
#include "platform/fc_screen.h"
#include "platform/game_window.h"
#include "ui/menu.h"
#include "platform/display.h"
#include "resources/bitmap.h"
#include "platform/window_events.h"
#include "resources/archive_reader.h"
#include "rewrite_startupsvc.h"
#include "game_memory.h"
#include "core/play_session.h"
#include "rewrite_windowsvc.h"
#include "native_windowsvc.h"
#include "platform/records.h"
#include <SDL3/SDL.h>
#include "ui/rewrite_configsvc.h"
#include "ui/rewrite_front_wait.h"

enum {
    WV_DISPLAY=0x48c890, WV_SPLASH_FILE=0x48c8a0,
    WV_DEFAULT_NAME=0x48c95c
};

static uint32_t menu_bitmap(uint32_t index) {
    return fc_bitmap_at(fc_get_u32(PC_MENU_ATLAS),index);
}

static void redraw(void) {
    fc_display_bars();
    uint32_t surface=fc_get_u32(PC_MENU_CARD);
    int32_t display=(int32_t)fc_get_u32(WV_DISPLAY);
    if(surface){
        fc_bitmap_draw(surface,0,0,0);
        uint32_t bar=menu_bitmap(176);
        if(bar)fc_bitmap_draw(bar,216,270,0);
        fc_menu_draw_progress();
    }else if(display>0){
        fc_bitmap_draw(menu_bitmap((uint32_t)display),0,0,0);
    }else if(display<0 && fc_get_u32(PC_PHASE)!=5 && fc_get_u8(PC_MENU_ACTIVE)){
        fc_menu_redraw();
    }else{
        fc_display_fill(0);
    }
}

void fc_main_window_init(uint32_t width,uint32_t height) {
    fc_desktop_begin((int)width,(int)height);
    fc_set_u8(PC_DISPLAY_FOCUS,1);
}

/* Drain queued events before each pump. A click may open a modal
   panel and publish more input, so retest menu ownership each time. */
int fc_window_drain(void) {
    int pumped=0;
    for(;;){
        FcDesktopEvent event=fc_desktop_next();
        switch(event.kind){
        case FC_DESKTOP_NONE:
            if(pumped)return 0;
            fc_screen_pump();
            pumped=1;
            continue;
        case FC_DESKTOP_CLOSE:
            fc_session_window_close();
            fc_set_u8(PC_DISPLAY_FOCUS,0);
            return 1;
        case FC_DESKTOP_MOTION:
            if(fc_get_u8(PC_MENU_ACTIVE))fc_menu_motion(event.x,event.y);
            break;
        case FC_DESKTOP_BUTTON:
            if(fc_get_u8(PC_MENU_ACTIVE))fc_menu_button(event.button,event.down);
            break;
        case FC_DESKTOP_REDRAW:
            redraw();
            break;
        }
        pumped=0;
    }
}

void fc_opening_picture(unsigned duration_ms) {
    uint8_t menu=fc_get_u8(PC_MENU_ACTIVE);
    fc_set_u8(PC_MENU_ACTIVE,0);
    fc_set_u32(WV_DISPLAY,0);
    uint32_t path=fc_config_data_path(FC_PATH_MISSIONS,WV_SPLASH_FILE);
    uint32_t surface=fc_bitmap_load(path);
    fc_set_u32(PC_MENU_CARD,surface);
    if(surface)fc_bitmap_draw(surface,0,0,0);
    uint64_t start=SDL_GetTicks();
    /* Drain keys and clicks from startup before accepting a new edge. */
    fc_process_events();
    int opening=fc_opening_begin();
    while(SDL_GetTicks()-start<duration_ms){
        fc_process_events();
        if(opening && fc_opening_pressed())break;
        if(SDL_GetTicks()-start<duration_ms)fc_wait_frontend();
    }
    if(opening)fc_opening_end();
    fc_set_u32(WV_DISPLAY,UINT32_MAX);
    fc_set_u8(PC_MENU_ACTIVE,menu);
}

void fc_request_exit(void) {
    uint32_t code=fc_session_request_exit(UINT32_MAX);
    fc_set_u8(PC_MENU_ACTIVE,0);
    fc_set_u32(PC_DISPLAY_CLOSING,1);
    fc_game_exit(code);
}

/* The profile sequence belongs to the main game session. Start it once,
   after reader and movie initialization, when shutdown first owns them. */
static uint32_t profile_seed;
static int cleanup_pending;
void fc_game_begin(void) {
    profile_seed=1;
    cleanup_pending=1;
}

void fc_session_defaults(void) {
    uint32_t session=fc_get_u32(PC_SESSION);
    const uint32_t settings[]={0,16,32,0,16,32,0,0,0,0,0,WV_DEFAULT_NAME,0};
    fc_set_u32(session,3);
    fc_set_u32(session+4,0);
    fc_set_u32(session+8,0);
    fc_set_u32(session+0x98,0);
    fc_set_u32(session+16,4);
    for(unsigned i=0;i<4;i++)
        fc_set_u32(session+24+i*4,wv_profile_draw(wv_profile_random(&profile_seed)));
    for(unsigned i=0;i<sizeof settings/sizeof *settings;i++)
        fc_set_u32(session+40+4*i,settings[i]);
    fc_set_u32(session+0x8c,0);
    fc_set_u32(session+0x90,0);
    fc_set_u32(session+0x94,0);
    fc_set_u32(session+0x5c,0);
    fc_set_u32(session+0x60,0);
    fc_set_u32(session+0x14,0);
}

void fc_game_cleanup(void) {
    if (!cleanup_pending) return;
    cleanup_pending=0;
    uint32_t closing=fc_get_u32(PC_DISPLAY_CLOSING);
    fc_set_u8(PC_MENU_ACTIVE,0);
    if (closing) fc_install_set_recovery(0);
    if(fc_get_u8(PC_DISPLAY_GLIDE) || fc_get_u8(PC_DISPLAY_THRASH))fc_display_status();
    fc_menu_release();
    fc_config_save_preferences();
    fc_game_audio_end();
    fc_reader_stop();
    fc_game_release(fc_get_u32(PC_SESSION));
    fc_game_release(fc_get_u32(PC_SCRIPT_USERS));
    fc_game_release(fc_get_u32(PC_SCRIPT_TIMERS));
    fc_game_release(fc_get_u32(PC_SCRIPT_SAMPLES));
    fc_arena_end();
    fc_display_close_buffers();
}
