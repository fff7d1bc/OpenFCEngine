/* Local profile selection, loadouts and map navigation. A change of page
   can redraw twice, once over the old layout and once over the new one. */
#include "platform/rewrite_display_layout.h"
#include "menu_internal.h"
#include "core/play_session.h"
#include "frontend_actions.h"
#include "maps/custom.h"
#include "rewrite_configsvc.h"
#include "video/installed_movie.h"
#include "video/movie.h"

static void layout(int redraw) {
    fc_menu_row_mask(redraw);
    fc_set_u32(PC_PAGE_LAYOUT,fc_local_page(menu_campaign(),fc_get_u32(PC_PLAYER_COUNT)));
    if (redraw) fc_menu_redraw();
}

static uint32_t difficulty(unsigned player) {
    return player?PC_MENU_DIFFICULTY_P2:PC_MENU_DIFFICULTY_P1;
}

void fc_menu_read_difficulty(unsigned player) {
    int8_t choice=(int8_t)menu_choice(difficulty(player));
    fc_set_u8(PC_SAVE_OPTION+player,(uint8_t)choice);
    fc_set_u32(menu_session()+(player?PC_SESSION_OPTION_TWO:PC_SESSION_OPTION_ONE),(uint32_t)choice);
}

static void select_title(int campaign) {
    fc_menu_select_row(campaign?PC_MENU_CW_TITLE:PC_MENU_PA_TITLE,
                       (int16_t)fc_get_u16(menu_map_row(campaign)+20));
}

void fc_menu_defaults(void) {
    layout(0);
    fc_set_u32(menu_session()+PC_SESSION_OPTION_ONE,1);
    fc_set_u32(menu_session()+PC_SESSION_OPTION_TWO,1);
    for (unsigned player=0;player<2;player++) {
        unsigned offset=player?PC_SESSION_OPTION_TWO:PC_SESSION_OPTION_ONE;
        fc_menu_select_row(difficulty(player),(int16_t)fc_get_u16(menu_session()+offset));
        /* The PC caches player one's difficulty for both players here. */
        fc_set_u8(PC_SAVE_OPTION+player,fc_get_u8(menu_session()+PC_SESSION_OPTION_ONE));
    }
    fc_menu_select_row(PC_MENU_PLAYERS_ROW,fc_get_u32(PC_PLAYER_COUNT)!=1);
    fc_menu_select_row(PC_MENU_MODE_ROW,(int8_t)fc_get_u8(PC_SAVE_MODE));
    select_title(0);
    select_title(1);
    fc_menu_enable_controls();
}

void fc_menu_commit_gear(unsigned player) {
    for (unsigned group=0;group<FC_MENU_GROUPS;group++) {
        int choice=menu_choice(pc_menu_weapon_icon(player,group));
        if ((unsigned)choice>=FC_MENU_CHOICES) continue;
        uint32_t id=fc_menu_item_id[group][choice];
        fc_set_u8(pc_saved_weapon(player,group),(uint8_t)id);
        fc_set_u32(menu_session()+pc_session_weapon_offset(player,group),id);
    }
}

static void show_gear(void) {
    for (unsigned player=0;player<2;player++) {
        for (unsigned group=0;group<FC_MENU_GROUPS;group++) {
            uint32_t id=fc_get_u32(menu_session()+pc_session_weapon_offset(player,group));
            unsigned index=id-16*group;
            if (index>=FC_MENU_IDS) continue;
            int16_t choice=(int16_t)fc_menu_item_row[group][index];
            uint32_t icon=pc_menu_weapon_icon(player,group);
            fc_menu_select_row(icon,choice);
            fc_menu_select_row(icon+PC_MENU_CARD_OFFSET,choice);
        }
    }
}

static void change_gear(unsigned player,unsigned id) {
    if (id<PC_MENU_WEAPON_ARROWS) {
        unsigned group=id%FC_MENU_GROUPS;
        int forward=id<FC_MENU_GROUPS;
        uint32_t icon=pc_menu_weapon_icon(player,group);
        uint32_t card=icon+PC_MENU_CARD_OFFSET;
        uint32_t shelf=pc_menu_weapon_shelf(group,fc_get_u8(PC_SAVE_MODE)==1,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_UNLOCKED));
        int16_t old=menu_choice(icon);
        int16_t choice=old;
        fc_set_u8(PC_MENU_WEAPON_PENDING+pc_menu_weapon_slot(player,group),1);
        /* The reward gate is independent of the current level's mask.
           One circuit also bounds an empty or corrupt shelf. */
        for (unsigned i=0;i<FC_MENU_CHOICES;i++) {
            fc_menu_step_row(icon,forward);
            choice=menu_choice(icon);
            if (choice==4 && !fc_get_u8(PC_SAVE_REWARDS+group)) continue;
            if ((unsigned)choice<FC_MENU_CHOICES && fc_get_u8(shelf+choice)) break;
        }
        fc_set_u8(PC_MENU_WEAPON_CHANGED,choice!=old);
        fc_set_u16(card+PC_MENU_ROW_CHOICE,(uint16_t)choice);
        fc_set_u32(card+PC_MENU_ROW_FLAGS,fc_get_u32(card+PC_MENU_ROW_FLAGS)|FC_ROW_DIRTY);
        menu_dirty_page();
    }
    /* Even a wrap to the same weapon leaves the icon pending. */
    if (fc_get_u8(PC_MENU_WEAPON_CHANGED)) {
        fc_menu_commit_gear(player);
        fc_menu_chime(FC_CHIME_WEAPON);
    } else fc_menu_chime(FC_CHIME_UNCHANGED);
}

static void change_mode(void) {
    if (!fc_custom_cycle()) {
        int campaign=!menu_campaign();
        fc_set_u8(PC_SAVE_MODE,(uint8_t)campaign);
        fc_set_u32(menu_session()+PC_SESSION_MODE,!campaign);
        fc_menu_select_row(PC_MENU_MODE_ROW,campaign);
        fc_menu_select_row(PC_MENU_OTHER_MODE,campaign);
        select_title(campaign);
        for (unsigned player=0;player<2;player++)
            for (unsigned group=0;group<FC_MENU_GROUPS;group++)
                fc_set_u32(menu_session()+pc_session_weapon_offset(player,group),16*group);
        show_gear();
        layout(1);
    }
    fc_menu_chime(FC_CHIME_MODE);
}

static void select_level(int display) {
    int slot=(int8_t)fc_get_u8(PC_SAVE_PA);
    int level=(int8_t)fc_get_u8(PC_SAVE_SELECTED+slot);
    fc_menu_select_row(PC_MENU_LEVEL,level);
    fc_menu_select_row(PC_MENU_LEVEL_SIDE,level);
    if (display) {
        fc_menu_draw_row(PC_MENU_LEVEL_SIDE);
        fc_set_u32(menu_session()+PC_SESSION_LEVEL,(uint32_t)level);
    }
}

static void change_level(int forward) {
    int slot=(int8_t)fc_get_u8(PC_SAVE_PA);
    int choice=menu_choice(PC_MENU_LEVEL);
    if (forward?choice>=(int8_t)fc_get_u8(PC_SAVE_RANK+slot):!choice) return;
    fc_menu_step_row(PC_MENU_LEVEL,forward);
    fc_menu_step_row(PC_MENU_LEVEL_SIDE,forward);
    fc_set_u8(PC_SAVE_SELECTED+slot,(uint8_t)menu_choice(PC_MENU_LEVEL));
    fc_set_u32(menu_session()+PC_SESSION_LEVEL,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_SELECTED+slot));
    fc_menu_chime(FC_CHIME_LEVEL);
}

static unsigned map_count(int campaign) {
    return campaign?FC_CAMPAIGN_SLOTS:FC_ASSAULT_SLOTS;
}

unsigned fc_menu_map_index(int campaign,uint32_t id) {
    unsigned i=0;
    while (i<map_count(campaign) && fc_get_u32(pc_menu_map_row(campaign,i))!=id) i++;
    return i;
}

static void choose_map(uint32_t id) {
    int campaign=menu_campaign();
    fc_set_u8(campaign?PC_SAVE_CW:PC_SAVE_PA,(uint8_t)fc_menu_map_index(campaign,id));
    select_title(campaign);
    fc_menu_draw_row(campaign?PC_MENU_CW_TITLE:PC_MENU_PA_TITLE);
    if (!campaign && fc_get_u32(PC_PLAYER_COUNT)==1) select_level(1);
    fc_menu_visibility();
    fc_menu_draw_row(pc_menu_sidebar(campaign));
    uint32_t panel=fc_get_u32(menu_page()+PC_MENU_MAP_PANEL);
    fc_menu_draw_button(panel,fc_get_u32(panel+PC_MENU_PANEL_BUTTONS)+PC_MENU_BUTTON_BYTES*map_count(campaign));
}

void fc_menu_restore(void) {
    fc_set_u32(menu_session()+PC_SESSION_MODE,!menu_campaign());
    fc_menu_select_row(PC_MENU_MODE_ROW,(int8_t)fc_get_u8(PC_SAVE_MODE));
    fc_menu_highlight_map(1,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_CW));
    fc_menu_highlight_map(0,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_PA));
    uint32_t players=(uint32_t)(int8_t)fc_get_u8(PC_SAVE_PLAYERS);
    fc_set_u32(PC_PLAYER_COUNT,players);
    fc_set_u32(menu_session()+PC_SESSION_PLAYERS,players);
    fc_menu_select_row(PC_MENU_PLAYERS_ROW,(int16_t)(players-1));

    /* Restore both rows but read the first player's row back twice, as
       on PC. Launch reads each row separately. */
    for (unsigned player=0;player<2;player++) {
        fc_set_u16(difficulty(player)+PC_MENU_ROW_CHOICE,(uint16_t)(int8_t)fc_get_u8(PC_SAVE_OPTION+player));
        fc_menu_read_difficulty(0);
    }
    for (unsigned group=0;group<FC_MENU_GROUPS;group++) {
        fc_set_u32(menu_session()+PC_SESSION_REWARDS+4*group,(uint32_t)(int8_t)fc_get_u8(PC_SAVE_REWARDS+group));
        for (unsigned player=0;player<2;player++)
            fc_set_u32(menu_session()+pc_session_weapon_offset(player,group),
                (uint32_t)(int8_t)fc_get_u8(pc_saved_weapon(player,group)));
    }
    show_gear();
    select_level(0);
    fc_set_u8(PC_DISPLAY_DESATURATE,fc_get_u8(PC_PROGRESS+40));
    layout(1);
}

void fc_menu_activate(FcMenuAction action,uint32_t id) {
    switch (action) {
    case FC_MENU_NEW:
        if (fc_confirm_action(FC_START_OVER)) {
            fc_config_reset_progress(0);
            fc_menu_restore();
        }
        break;
    case FC_MENU_LOAD:
        if (fc_progress_slots(1)) fc_menu_restore();
        break;
    case FC_MENU_SAVE:
        fc_set_u8(PC_SAVE_PLAYERS,fc_get_u8(PC_PLAYER_COUNT));
        fc_menu_commit_gear(0);
        fc_menu_commit_gear(1);
        fc_progress_slots(0);
        break;
    case FC_MENU_HOST:
    case FC_MENU_JOIN:
        fc_network_notice(action==FC_MENU_HOST);
        break;
    case FC_MENU_SETTINGS:
        fc_edit_preferences();
        fc_set_u32(PC_PHASE,fc_get_u32(PC_MENU_PREFERENCES_RESULT));
        fc_set_u32(PC_MENU_ACTION,fc_get_u32(PC_PHASE));
        break;
    case FC_MENU_HELP:
        fc_session_help(0);
        fc_movie_request(fc_get_u8(PC_SAVE_MODE)==1?FC_CRIME_RULES_MOVIE:FC_ASSAULT_RULES_MOVIE,
                         mc_media_top(fc_get_u8(PC_DISPLAY_FULL)),30,512,288);
        break;
    case FC_MENU_QUIT:
        if (fc_confirm_action(FC_QUIT_GAME)) fc_set_u32(PC_MENU_ACTION,FC_PHASE_LEAVE);
        break;
    case FC_MENU_PLAYERS:
        fc_menu_step_row(PC_MENU_PLAYERS_ROW,1);
        fc_set_u32(PC_PLAYER_COUNT,(uint32_t)(menu_choice(PC_MENU_PLAYERS_ROW)+1));
        fc_set_u32(menu_session()+PC_SESSION_PLAYERS,(uint32_t)(int16_t)fc_get_u16(PC_MENU_PLAYERS_VALUE));
        layout(1);
        fc_menu_chime(FC_CHIME_PLAYERS);
        break;
    case FC_MENU_MODE:
        change_mode();
        break;
    case FC_MENU_MOVIE: {
        uint32_t name=fc_get_u32(menu_map_row(menu_campaign())+8);
        fc_movie_request(name?fc_game_pointer(name):NULL,mc_media_top(fc_get_u8(PC_DISPLAY_FULL)),30,512,288);
        break;
    }
    case FC_MENU_START:
        fc_set_u32(PC_MENU_ACTION,FC_PHASE_PLAY);
        fc_menu_chime(FC_CHIME_START);
        break;
    case FC_MENU_LEAVE:
        fc_set_u32(FC_LOCAL_ROLE,UINT32_MAX);
        break;
    case FC_MENU_GEAR_ONE:
    case FC_MENU_GEAR_TWO:
        change_gear(action==FC_MENU_GEAR_TWO,id);
        break;
    case FC_MENU_DIFFICULTY_ONE:
    case FC_MENU_DIFFICULTY_TWO: {
        unsigned player=action==FC_MENU_DIFFICULTY_TWO;
        fc_menu_step_row(difficulty(player),id!=6);
        fc_menu_read_difficulty(player);
        fc_menu_chime(FC_CHIME_OPTION);
        break;
    }
    case FC_MENU_MAP:
        choose_map(id);
        break;
    case FC_MENU_BRIEF:
        fc_menu_play_outro(menu_map_row(menu_campaign()));
        break;
    case FC_MENU_LEVEL:
        change_level(id==0);
        break;
    case FC_MENU_NONE:
        break;
    }
}
