/* Mission launch, loading art and progress on return to the menu. */
#include "platform/rewrite_display_layout.h"
#include "menu_internal.h"
#include "rewrite_configsvc.h"
#include "core/play_session.h"
#include "platform/display.h"
#include "platform/rewrite_startupsvc.h"
#include "resources/bitmap.h"
#include "video/movie.h"

enum { PC_LAX_CARD=0x488c50, PC_LAX_ARCHIVE=0x488c5c };

void fc_menu_draw_progress(void) {
    uint32_t image=fc_bitmap_at(fc_get_u32(PC_MENU_ATLAS),177);
    if (image && fc_get_u32(PC_MENU_PROGRESS)) fc_bitmap_draw(image,220,274,fc_get_u32(PC_MENU_PROGRESS));
}

void fc_menu_progress(uint32_t pixels) {
    fc_session_loading_bar(pixels);
    fc_set_u32(PC_MENU_PROGRESS,pixels);
    fc_menu_draw_progress();
}

void fc_menu_resize(void) {
    if (fc_get_u32(PC_DISPLAY_WIDTH)!=640 || fc_get_u32(PC_DISPLAY_HEIGHT)!=480)
        fc_display_setup(640,480,fc_get_u8(PC_DISPLAY_FULL),1);
}

/* Ordinary missions change resolution first. LAX stage two loads its
   bitmap before asking the display to change modes. */
static void loading_card(uint32_t mission,int second) {
    if (!second) fc_menu_resize();
    uint32_t name=second?PC_LAX_CARD:fc_get_u32(mission+16);
    fc_set_u32(PC_MENU_CARD,fc_bitmap_load(fc_config_data_path(FC_PATH_MISSIONS,name)));
    if (second) fc_menu_resize();
    if (fc_get_u32(PC_MENU_CARD)) fc_bitmap_draw(fc_get_u32(PC_MENU_CARD),0,0,0);
    uint32_t frame=fc_bitmap_at(fc_get_u32(PC_MENU_ATLAS),176);
    if (frame) fc_bitmap_draw(frame,216,270,0);
    fc_menu_progress(0);
}

static void mission_path(uint32_t source) {
    if (!source) {
        fc_set_u8(PC_MENU_PATH,0);
        return;
    }
    const char *path=fc_game_pointer(source);
    memcpy(fc_game_pointer(PC_MENU_PATH),path,strlen(path)+1);
}

static void publish_players(void) {
    uint32_t players=fc_get_u32(PC_PLAYER_COUNT);
    fc_set_u32(menu_session()+PC_SESSION_PLAYERS,players);
    fc_set_u8(PC_SAVE_PLAYERS,(uint8_t)players);
    if (fc_get_u8(PC_SAVE_MODE)==FC_MENU_CAMPAIGN && players==2) {
        int8_t common=fc_coop_option((int8_t)fc_get_u8(PC_SAVE_OPTION),(int8_t)fc_get_u8(PC_SAVE_OPTION+1));
        fc_set_u8(PC_SAVE_OPTION+1,(uint8_t)common);
        fc_set_u8(PC_SAVE_OPTION,(uint8_t)common);
    }
    fc_set_u32(menu_session()+PC_SESSION_OPTION_ONE,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_OPTION));
    fc_set_u32(menu_session()+PC_SESSION_OPTION_TWO,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_OPTION+1));
    if (!menu_campaign() && players==1) {
        int slot=(int8_t)fc_get_u8(PC_SAVE_PA);
        fc_set_u32(menu_session()+PC_SESSION_LEVEL,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_SELECTED+slot));
    }
}

void fc_menu_launch(void) {
    uint32_t mission=menu_map_row(menu_campaign());
    fc_set_u8(PC_MENU_RUNNING,1);
    uint32_t path=fc_config_mission_path(fc_get_u32(mission+4));
    fc_set_u8(PC_MENU_LAX,0);
    mission_path(path);
    if (path) loading_card(mission,0);
    fc_menu_commit_gear(0);
    fc_menu_commit_gear(1);
    fc_menu_read_difficulty(0);
    fc_menu_read_difficulty(1);
    publish_players();
}

void fc_menu_play_outro(uint32_t mission) {
    fc_display_fill(0);
    uint32_t name=fc_get_u32(mission+12);
    fc_movie_request(name?fc_game_pointer(name):NULL,0,41,640,398);
}

static int campaign_result(void) {
    if (fc_get_u32(menu_session()+PC_SESSION_STATUS)==FC_STATUS_SUCCESS) {
        if (fc_lax_slot(fc_get_u8(PC_SAVE_MODE),fc_get_u8(PC_SAVE_CW)) && !fc_get_u8(PC_MENU_LAX)) {
            uint32_t path=fc_mission_start_ok(1)?fc_config_mission_path(PC_LAX_ARCHIVE):0;
            mission_path(path);
            if (path) loading_card(0,1);
            fc_set_u8(PC_MENU_LAX,1);
            if (!fc_get_u8(PC_MENU_PATH)) return 1;
            if (fc_display_status()) fc_game_exit(UINT32_MAX);
            return 0;
        }
        fc_set_u8(PC_MENU_LAX,0);
        fc_menu_play_outro(menu_map_row(1));
        FcCampaignAdvance next=fc_campaign_advance((int8_t)fc_get_u8(PC_SAVE_CW),
                                                   (int8_t)fc_get_u8(PC_SAVE_UNLOCKED));
        if (next.action!=FC_PROGRESS_KEEP) fc_set_u8(PC_SAVE_UNLOCKED,next.unlocked);
        if (next.action==FC_PROGRESS_NEXT) {
            fc_set_u8(PC_SAVE_CW,next.selected);
            fc_menu_highlight_map(1,next.selected);
        }
    }
    return fc_get_u32(menu_session()+PC_SESSION_STATUS)!=FC_STATUS_RETRY;
}

static int assault_finale(int finished) {
    uint32_t width=fc_get_u32(PC_DISPLAY_WIDTH),height=fc_get_u32(PC_DISPLAY_HEIGHT);
    uint32_t mission=menu_map_row(0);
    fc_set_u8(PC_SAVE_RANK+(int8_t)fc_get_u8(PC_SAVE_PA),FC_ASSAULT_LEVELS);
    /* Only the first five ranks participate in the all-maps flag. */
    fc_set_u8(PC_SAVE_COMPLETE,1);
    for (unsigned index=0;index<FC_ASSAULT_REQUIRED;index++) {
        if ((int8_t)fc_get_u8(PC_SAVE_RANK+index)<=FC_LAST_DIFFICULTY) {
            fc_set_u8(PC_SAVE_COMPLETE,0);
            break;
        }
    }
    if ((int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0) fc_display_status();
    fc_menu_resize();
    fc_menu_play_outro(mission);
    if (fc_get_u32(PC_PHASE)==FC_PHASE_RELOAD && fc_get_u8(PC_SAVE_PA)==FC_ASSAULT_SLOTS-1) {
        fc_set_u32(PC_PHASE,FC_PHASE_RESULT);
        return 1;
    }
    if (!finished) {
        if (width!=640 || height!=480) fc_display_setup(width,height,fc_get_u8(PC_DISPLAY_FULL),1);
        if ((int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0) fc_display_status();
    }
    return 0;
}

static int assault_result(void) {
    int finished=fc_get_u32(PC_PHASE)!=FC_PHASE_RELOAD &&
                 fc_get_u32(menu_session()+PC_SESSION_STATUS)!=FC_STATUS_RETRY;
    fc_set_u32(FC_LOCAL_ROLE,UINT32_MAX);
    int slot=(int8_t)fc_get_u8(PC_SAVE_PA);
    int8_t selected=(int8_t)fc_get_u8(PC_SAVE_SELECTED+slot);
    uint32_t live=fc_get_u32(menu_session()+PC_SESSION_LEVEL);
    if (fc_level_advanced(selected,live) && fc_get_u32(PC_PLAYER_COUNT)==1) {
        enum FcAdvance step=fc_assault_advance(selected,(int8_t)fc_get_u8(PC_SAVE_RANK+slot));
        if (step==FC_PROGRESS_COMPLETE) {
            if (assault_finale(finished)) return 1;
        } else if (step==FC_PROGRESS_NEXT) {
            fc_set_u8(PC_SAVE_SELECTED+slot,(uint8_t)(selected+1));
            fc_set_u8(PC_SAVE_RANK+slot,fc_get_u8(PC_SAVE_RANK+slot)+1);
            fc_set_u32(menu_session()+PC_SESSION_LEVEL,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_SELECTED+slot));
        }
    }
    if (fc_get_u32(PC_PHASE)==FC_PHASE_RELOAD) loading_card(menu_map_row(menu_campaign()),0);
    return finished;
}

int fc_menu_mission_result(void) {
    fc_session_mission_result();
    return menu_campaign()?campaign_result():assault_result();
}
