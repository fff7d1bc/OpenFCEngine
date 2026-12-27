#ifndef FC_GAME_HUD_H
#define FC_GAME_HUD_H
#include <stdint.h>

/* Live menu and HUD colours are converted in place when the stream opens. */
enum { PC_HUD_INKS=0x48b2b0, PC_HUD_FONT_COUNT=0x4a28c0 };

/* Four radar border rectangles and a center fill. Each holds x, y,
   width and height in four signed halfwords. */
enum { PC_RADAR_RECTS=0x48c5e0, PC_TACTICAL_MARKER_TEXT=0x48c838 };
static inline uint32_t pc_radar_rect(unsigned slot) {
    return PC_RADAR_RECTS+8*slot;
}

/* A font has a 28-byte header and one lookup byte per character.
   The resource word is also needed when the mission frees the font. */
enum { PC_HUD_FONTS=0x4a1fd8, PC_HUD_FONT_SOURCE=24, PC_HUD_FONT_BYTES=28+256 };
static inline uint32_t pc_hud_font(unsigned index) {
    return PC_HUD_FONTS+PC_HUD_FONT_BYTES*index;
}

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
