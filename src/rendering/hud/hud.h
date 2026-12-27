#ifndef FC_GAME_HUD_H
#define FC_GAME_HUD_H
#include <stdint.h>

/* Live menu and HUD colours are converted in place when the stream opens. */
enum { PC_HUD_INKS=0x48b2b0, PC_HUD_FONT_COUNT=0x4a28c0 };

void fc_reset_hud(void);
void fc_register_font(uint32_t resource);
void fc_select_hud_font(void);
void fc_draw_text(const char *text,uint32_t x,uint32_t y,uint16_t ink);
void fc_draw_panel(uint32_t colour,uint32_t x,uint32_t y,uint32_t width,uint32_t height,int translucent);
void fc_update_radio(int draw);
void fc_draw_radio(uint32_t camera);
void fc_draw_tactical(uint32_t actor,uint32_t center);
void fc_draw_radar(uint32_t actor,uint32_t position,uint32_t direction);
void fc_draw_hud(uint32_t player);
void fc_results_board(void);
#endif
