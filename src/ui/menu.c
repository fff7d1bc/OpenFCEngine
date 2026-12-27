/* Menu presentation and event pacing. */
#include "menu_internal.h"
#include "frontend_actions.h"
#include "rewrite_configsvc.h"
#include "rewrite_front_wait.h"
#include "audio/game_audio.h"
#include "core/play_session.h"
#include "platform/display.h"
#include "platform/mission_clock.h"
#include "platform/rewrite_startupsvc.h"
#include "platform/window_events.h"
#include "resources/bitmap.h"
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <stdlib.h>

enum { PC_MENU_GLIDE=0x511fa4, PC_MENU_THRASH=0x511fe4 };

void fc_menu_init(void) {
    fc_config_reset_progress(1);
    fc_set_u32(PC_MENU_ATLAS,fc_bitmap_load_list(0x488c80));
    if (fc_get_u32(PC_MENU_ATLAS)) fc_menu_defaults();
}

static int hardware_selected(void) {
    return fc_get_u8(PC_MENU_GLIDE) || fc_get_u8(PC_MENU_THRASH);
}

static void release_card(void) {
    fc_bitmap_release(fc_get_u32(PC_MENU_CARD));
    fc_set_u32(PC_MENU_CARD,0);
}

int fc_menu_close(void) {
    if (fc_get_u32(PC_MENU_CARD)) {
        release_card();
        fc_display_fill(0);
    }
    if (hardware_selected() && fc_display_status()) {
        fc_explain(FC_3D_FAILED);
        return 0;
    }
    /* Consult both options again after the device transition. */
    if (hardware_selected() || fc_display_select(fc_get_u8(PC_MENU_RESTORE))==1) return 1;
    fc_explain(FC_DISPLAY_FAILED);
    return 0;
}

void fc_menu_release(void) {
    FcInstallLevels levels;
    levels.movie=fc_get_u8(PC_SAVE_EFFECTS+2);
    levels.music=fc_get_u8(PC_SAVE_MUSIC);
    levels.effects=fc_get_u8(PC_SAVE_EFFECTS);
    fc_install_save_levels(levels);
    if (fc_get_u32(PC_MENU_ATLAS)) fc_bitmap_free_list(fc_get_u32(PC_MENU_ATLAS));
    if (fc_get_u32(PC_MENU_CARD)) release_card();
}

static void restore_progress(void) {
    fc_set_u32(FC_LOCAL_ROLE,UINT32_MAX);
    for (unsigned group=0;group<FC_MENU_GROUPS;group++)
        fc_set_u8(PC_SAVE_REWARDS+group,fc_get_u8(menu_session()+PC_SESSION_REWARDS+4*group));
    int16_t level=(int16_t)fc_get_u32(menu_session()+PC_SESSION_LEVEL);
    fc_menu_select_row(PC_MENU_LEVEL,level);
    fc_menu_select_row(PC_MENU_LEVEL_SIDE,level);
    fc_menu_row_mask(1);
    fc_menu_enable_controls();
    fc_menu_restore();
    fc_menu_row_mask(0);
}

static uint32_t menu_action(uint32_t elapsed) {
    if (!fc_get_u8(PC_MENU_ACTIVE)) return fc_get_u32(PC_MENU_ACTION);
    if (fc_get_u32(PC_PHASE)==FC_PHASE_LEAVE) return FC_PHASE_LEAVE;
    if ((int32_t)fc_get_u32(FC_LOCAL_ROLE)>=0) {
        fputs("Unsupported network role in local menu\n",stderr);
        abort();
    }
    fc_menu_tick_panels(elapsed);
    uint32_t action=fc_get_u32(PC_MENU_ACTION);
    if (action==FC_PHASE_PLAY && !fc_mission_start_ok(0)) action=0;
    fc_set_u32(PC_MENU_ACTION,0);
    if (action==FC_PHASE_PLAY) fc_menu_launch();
    return action;
}

static uint32_t wait_for_action(void) {
    /* Measure each action from the preceding post-tick sample. */
    FcMenuPacing pace={0};
    uint32_t last_ms=(uint32_t)(fc_monotonic_us()/1000u);
    for (;;) {
        fc_process_events();
        uint32_t begin_ms=(uint32_t)(fc_monotonic_us()/1000u);
        uint32_t action=menu_action(fc_menu_elapsed(last_ms,begin_ms));
        uint32_t remaining_ms=fc_preview_remaining_ms();
        if (fc_menu_picture_wait(pace,remaining_ms,begin_ms,action)) fc_wait_frontend();
        uint32_t end_ms=(uint32_t)(fc_monotonic_us()/1000u);
        fc_menu_observe(&pace,remaining_ms,begin_ms,end_ms);
        if (fc_menu_idle(last_ms,begin_ms,end_ms,action) && !fc_menu_expiring(pace,end_ms))
            fc_wait_frontend();
        if (action) return action;
        last_ms=end_ms;
    }
}

uint32_t fc_menu_run(void) {
    fc_session_load_failure();
    restore_progress();
    fc_game_audio_end();
    fc_set_u8(PC_MENU_RESTORE,fc_get_u8(PC_MENU_FULL));
    fc_set_u8(PC_MENU_ACTIVE,1);
    if (hardware_selected() && fc_display_status()) fc_game_exit(UINT32_MAX);
    fc_menu_resize();
    fc_menu_redraw();

    uint32_t action=wait_for_action();
    fc_set_u8(PC_MENU_ACTIVE,0);
    SDL_Delay(500);
    fc_play_menu_sound(0);
    fc_game_audio_begin();
    fc_session_check_pixel_format();
    fc_set_effects_volume(fc_get_u8(PC_SAVE_EFFECTS));
    fc_set_music_volume(fc_get_u8(PC_SAVE_MUSIC));
    fc_set_movie_volume(fc_get_u8(PC_SAVE_EFFECTS+2));
    return action;
}
