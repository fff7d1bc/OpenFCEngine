#ifndef FC_MENU_INTERNAL_H
#define FC_MENU_INTERNAL_H

#include "menu.h"
#include "platform/records.h"
#include "gameplay/rewrite_session_layout.h"
#include "rewrite_menu_layout.h"
#include "native_frontsvc.h"
#include "native_menucallback.h"
#include "native_menuops.h"
#include "local_play.h"
#include "menu_chime.h"

/* PC records shared with the overlay, the mission loop and saved progress.
   Read the current page and session again after calls that can replace them. */
enum {
    PC_MENU_MODE_ROW=0x4876c0, PC_MENU_PLAYERS_ROW=0x4876d4,
    PC_MENU_PLAYERS_VALUE=0x48791e, PC_MENU_OTHER_MODE=0x4879e0,
    PC_MENU_ASSAULT_ROWS=0x488250, PC_MENU_CAMPAIGN_ROWS=0x4882e0,
    PC_MENU_LEVEL=0x488800, PC_MENU_LEVEL_SIDE=0x488814,
    PC_MENU_CARD=0x499a7c,
    PC_MENU_LAST_X=0x499a80, PC_MENU_LAST_Y=0x499a84, PC_MENU_LAST_HELD=0x499a88,
    PC_MENU_X=0x499a90, PC_MENU_Y=0x499a94, PC_MENU_HELD=0x499a98,
    PC_MENU_ACTIVE=0x499a9c, PC_MENU_ATLAS=0x499aa4,
    PC_MENU_LAX=0x499abc, PC_MENU_PROGRESS=0x499ac0,
    PC_MENU_FULL=0x4a0060, PC_MENU_WIDTH=0x511d18, PC_MENU_HEIGHT=0x511d1c,
    PC_MENU_PATH=0x4cdb00, PC_MENU_RESTORE=0x512064
};

static inline uint32_t menu_page(void) { return fc_get_u32(PC_PAGE_LAYOUT); }
static inline uint32_t menu_session(void) { return fc_get_u32(PC_SESSION); }
static inline int menu_campaign(void) { return fc_get_u8(PC_SAVE_MODE)!=0; }
static inline int16_t menu_choice(uint32_t row) { return (int16_t)fc_get_u16(row+PC_MENU_ROW_CHOICE); }
static inline void menu_dirty_page(void) {
    uint32_t flags=menu_page()+16;
    fc_set_u32(flags,fc_get_u32(flags)|FC_ROW_DIRTY);
}
static inline uint32_t menu_map_row(int campaign) {
    return mo_row_address(campaign?PC_MENU_CAMPAIGN_ROWS:PC_MENU_ASSAULT_ROWS,
                          fc_get_u8(campaign?PC_SAVE_CW:PC_SAVE_PA));
}

void fc_menu_select_row(uint32_t row,int16_t choice);
void fc_menu_step_row(uint32_t row,int forward);
void fc_menu_draw_row(uint32_t row);
int fc_menu_button_size(uint32_t button,uint32_t *width,uint32_t *height);
void fc_menu_clear_buttons(uint32_t panel);
void fc_menu_draw_button(uint32_t panel,uint32_t button);
void fc_menu_visibility(void);
void fc_menu_enable_controls(void);
void fc_menu_highlight_map(int campaign,unsigned button);
void fc_menu_tick_panels(uint32_t elapsed);
void fc_menu_activate(FcMenuAction action,uint32_t id);
unsigned fc_menu_map_index(int campaign,uint32_t id);
void fc_menu_read_difficulty(unsigned player);
void fc_menu_defaults(void);
void fc_menu_row_mask(int redraw);
void fc_menu_play_outro(uint32_t mission);
void fc_menu_launch(void);
void fc_menu_resize(void);
int fc_mission_start_ok(int continuation);

#endif
