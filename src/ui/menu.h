#ifndef FC_PLAYER_MENU_H
#define FC_PLAYER_MENU_H
#include <stdint.h>

/* The main menu persists across launches, retries and campaign transitions. */
void fc_menu_init(void);
uint32_t fc_menu_run(void);
int fc_menu_mission_result(void);
void fc_menu_redraw(void);
void fc_menu_draw_progress(void);
void fc_menu_motion(int32_t x,int32_t y);
void fc_menu_button(unsigned button,int down);
void fc_menu_release(void);
int fc_menu_close(void);
void fc_menu_progress(uint32_t pixels);

/* Custom map selection borrows the current loadout and restores the
   stock page when the player returns. */
void fc_menu_commit_gear(unsigned player);
void fc_menu_restore(void);

#endif
