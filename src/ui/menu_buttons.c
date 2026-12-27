/* Mouse input can change the active page while we scan it. Always finish
   this panel, then read the next panel from the current page. */
#include "menu_internal.h"
#include "maps/custom.h"

static int inside(uint32_t cursor,uint32_t origin,uint32_t size) {
    return (int32_t)cursor>=(int32_t)origin && (int32_t)cursor<(int32_t)(origin+size);
}

static int update_button(uint32_t panel,uint32_t button) {
    uint32_t flags=fc_get_u32(button+PC_MENU_BUTTON_FLAGS);
    if ((flags&(FC_BUTTON_DISABLED|FC_BUTTON_HIDDEN)) || fc_custom_blocks_button(button))
        return 0;
    uint32_t width,height;
    if (!fc_menu_button_size(button,&width,&height)) return 0;

    int over=inside(fc_get_u32(PC_MENU_X),fc_get_u32(button+8),width) &&
             inside(fc_get_u32(PC_MENU_Y),fc_get_u32(button+12),height);
    int down=fc_get_u8(PC_MENU_HELD)&1;
    uint32_t row=button+PC_MENU_BUTTON_ROW;
    FcMenuButtonState state=fc_menu_button_step(fc_get_u32(button+4),flags,
        fc_get_u16(row+PC_MENU_ROW_CHOICE),(int16_t)fc_get_u16(row+PC_MENU_CHOICE_COUNT),over,down);
    fc_set_u16(row+PC_MENU_ROW_CHOICE,state.choice);
    if (flags!=state.flags) {
        fc_set_u32(button+PC_MENU_BUTTON_FLAGS,state.flags);
        if (fc_get_u8(button+PC_MENU_BUTTON_BACKING)) {
            /* Only campaign map choices are limited by the unlocked ordinal.
               Rejected choices are also unhandled by the enclosing page. */
            if (fc_get_u32(button+PC_MENU_BUTTON_ACTION)==FC_MENU_MAP && fc_get_u8(PC_SAVE_MODE)==1 &&
                (int)fc_menu_map_index(1,fc_get_u32(button))>(int8_t)fc_get_u8(PC_SAVE_UNLOCKED)) {
                fc_menu_chime(FC_CHIME_REJECT);
                fc_set_u32(button+PC_MENU_BUTTON_FLAGS,0);
                return 0;
            }
            fc_menu_clear_buttons(panel);
            fc_set_u32(button+PC_MENU_BUTTON_FLAGS,state.flags);
        }
        fc_menu_draw_button(panel,button);
    }
    if (state.activate) {
        fc_menu_chime(FC_CHIME_PRESS);
        fc_menu_activate((FcMenuAction)fc_get_u32(button+PC_MENU_BUTTON_ACTION),fc_get_u32(button));
    }
    return over && down;
}

static int scan_page(void) {
    int accepted=0;
    for (unsigned i=0;i<4;i++) {
        uint32_t panel=fc_get_u32(menu_page()+4*i);
        if (!panel) continue;
        for (int32_t j=0;j<(int32_t)fc_get_u32(panel+PC_MENU_PANEL_BUTTON_COUNT);j++) {
            uint32_t button=fc_get_u32(panel+PC_MENU_PANEL_BUTTONS)+PC_MENU_BUTTON_BYTES*j;
            accepted|=update_button(panel,button);
        }
    }
    return accepted;
}

void fc_menu_motion(int32_t x,int32_t y) {
    if (fc_get_u32(PC_MENU_X)==(uint32_t)x && fc_get_u32(PC_MENU_Y)==(uint32_t)y) return;
    fc_set_u32(PC_MENU_LAST_X,fc_get_u32(PC_MENU_X));
    fc_set_u32(PC_MENU_LAST_Y,fc_get_u32(PC_MENU_Y));
    fc_set_u32(PC_MENU_X,(uint32_t)x);
    fc_set_u32(PC_MENU_Y,(uint32_t)y);
    scan_page();
}

void fc_menu_button(unsigned button,int down) {
    uint32_t held=mo_change_buttons(fc_get_u32(PC_MENU_HELD),button,down);
    if (held==fc_get_u32(PC_MENU_HELD)) return;
    fc_set_u32(PC_MENU_LAST_HELD,fc_get_u32(PC_MENU_HELD));
    fc_set_u32(PC_MENU_HELD,held);
    int accepted=scan_page();
    if (down && !accepted) fc_menu_chime(FC_CHIME_REJECT);
}
