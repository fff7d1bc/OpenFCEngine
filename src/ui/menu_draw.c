/* Bitmap panels and their shared animation timer. A redraw can enter the
   window pump, so panel and button lists are read from the current page. */
#include "menu_internal.h"
#include "resources/bitmap.h"
#include "resources/native_bitmapio.h"
#include "core/play_session.h"
#include "rewrite_front_wait.h"

enum { ROW_ANIMATED=2 };

static uint32_t graphic(uint32_t number) {
    return fc_bitmap_at(fc_get_u32(PC_MENU_ATLAS),number);
}

static uint32_t row_image(uint32_t row,int16_t choice,int mark) {
    if (choice<0 || choice>=(int16_t)fc_get_u16(row+PC_MENU_CHOICE_COUNT)) return 0;
    uint32_t image=graphic(fc_get_u32(fc_get_u32(row+8)+4u*choice));
    if (image) fc_set_u16(row+PC_MENU_ROW_CHOICE,(uint16_t)choice);
    /* Even an empty atlas slot can request a repaint. */
    if (mark && fc_row_visible(fc_get_u32(row+PC_MENU_ROW_FLAGS))) {
        fc_set_u32(row+PC_MENU_ROW_FLAGS,fc_get_u32(row+PC_MENU_ROW_FLAGS)|FC_ROW_DIRTY);
        menu_dirty_page();
    }
    return image;
}

void fc_menu_select_row(uint32_t row,int16_t choice) {
    row_image(row,choice,1);
}

void fc_menu_step_row(uint32_t row,int forward) {
    uint16_t choice=(uint16_t)(menu_choice(row)+(forward?1:-1));
    uint16_t count=fc_get_u16(row+PC_MENU_CHOICE_COUNT);
    if (mc_needs_wrap(choice,count,forward)) choice=(uint16_t)mc_wrap(count,forward);
    fc_set_u16(row+PC_MENU_ROW_CHOICE,choice);
    if (fc_row_visible(fc_get_u32(row+PC_MENU_ROW_FLAGS))) {
        fc_set_u32(row+PC_MENU_ROW_FLAGS,fc_get_u32(row+PC_MENU_ROW_FLAGS)|FC_ROW_DIRTY);
        menu_dirty_page();
    }
}

void fc_menu_draw_row(uint32_t row) {
    if (!fc_row_visible(fc_get_u8(row+PC_MENU_ROW_FLAGS))) return;
    uint32_t image=row_image(row,menu_choice(row),0);
    if (image) fc_bitmap_draw(image,fc_get_u32(row),fc_get_u32(row+4),0);
}

static uint32_t button_image(uint32_t button,enum FcButtonFace face) {
    uint32_t row=button+PC_MENU_BUTTON_ROW;
    int index=3*menu_choice(row)+(int)face;
    return graphic(fc_get_u32(fc_get_u32(row+8)+4u*index));
}

int fc_menu_button_size(uint32_t button,uint32_t *width,uint32_t *height) {
    for (unsigned face=0;face<3;face++) {
        uint32_t image=button_image(button,(enum FcButtonFace)face);
        if (!image) continue;
        *width=fc_get_u32(image+BIO_WIDTH);
        *height=fc_get_u32(image+BIO_HEIGHT);
        return 1;
    }
    return 0;
}

void fc_menu_draw_button(uint32_t panel,uint32_t button) {
    uint32_t flags=fc_get_u32(button+PC_MENU_BUTTON_FLAGS);
    if (flags&FC_BUTTON_HIDDEN) return;
    enum FcButtonFace face=fc_button_face(flags);
    uint32_t image=button_image(button,face);
    if (!image && face!=FC_FACE_NORMAL) image=button_image(button,FC_FACE_NORMAL);
    if (!image) return;

    /* Selected map buttons have a one-based backing graphic. */
    int backing=(int8_t)fc_get_u8(button+PC_MENU_BUTTON_BACKING);
    if (backing) {
        uint32_t table=fc_get_u32(panel+PC_MENU_PANEL_BACKINGS);
        if (table) {
            uint32_t behind=graphic(fc_get_u32(table+4u*(backing-1)));
            if (behind) fc_bitmap_draw(behind,fc_get_u32(panel),fc_get_u32(panel+4),0);
        }
    }
    fc_bitmap_draw(image,fc_get_u32(button+8),fc_get_u32(button+12),0);
}

static void enable_button(uint32_t button,int enable) {
    if (enable) fc_set_u32(button+PC_MENU_BUTTON_FLAGS,fc_get_u32(button+PC_MENU_BUTTON_FLAGS)&~(unsigned)FC_BUTTON_DISABLED);
    else fc_set_u32(button+PC_MENU_BUTTON_FLAGS,fc_get_u32(button+PC_MENU_BUTTON_FLAGS)|FC_BUTTON_DISABLED);
}

static void show_button(uint32_t button,int show) {
    if (show) {
        fc_set_u32(button+PC_MENU_BUTTON_FLAGS,fc_get_u32(button+PC_MENU_BUTTON_FLAGS)&~(unsigned)FC_BUTTON_HIDDEN);
        fc_set_u32(button+PC_MENU_BUTTON_DIRTY,fc_get_u32(button+PC_MENU_BUTTON_DIRTY)|1);
        menu_dirty_page();
    } else fc_set_u32(button+PC_MENU_BUTTON_FLAGS,fc_get_u32(button+PC_MENU_BUTTON_FLAGS)|FC_BUTTON_HIDDEN);
}

void fc_menu_visibility(void) {
    int campaign=menu_campaign();
    int progress=campaign?(int8_t)fc_get_u8(PC_SAVE_CW):
        (int8_t)fc_get_u8(PC_SAVE_RANK+(uint32_t)(int8_t)fc_get_u8(PC_SAVE_PA));
    int limit=campaign?(int8_t)fc_get_u8(PC_SAVE_UNLOCKED):FC_LAST_DIFFICULTY;
    int unlocked=fc_menu_unlocked(campaign,progress,limit);
    show_button(campaign?PC_MENU_CW_MOVIE:PC_MENU_PA_MOVIE,unlocked);
    if (!campaign) enable_button(PC_MENU_PA_LAST_MAP,fc_get_u8(PC_SAVE_COMPLETE));
    show_button(PC_MENU_MAIN_BUTTONS+10*PC_MENU_BUTTON_BYTES,campaign);
    uint32_t flags=pc_menu_sidebar(campaign)+PC_MENU_ROW_FLAGS;
    if (unlocked) fc_set_u32(flags,fc_get_u32(flags)&~(unsigned)FC_ROW_HIDDEN);
    else fc_set_u32(flags,fc_get_u32(flags)|FC_ROW_HIDDEN);
}

void fc_menu_enable_controls(void) {
    for (unsigned player=0;player<2;player++) {
        uint32_t buttons=player?PC_MENU_GEAR_P2:PC_MENU_GEAR_P1;
        for (unsigned i=0;i<PC_MENU_GEAR_PER_PLAYER;i++)
            enable_button(buttons+i*PC_MENU_BUTTON_BYTES,1);
    }
    enable_button(PC_MENU_MAIN_BUTTONS+9*PC_MENU_BUTTON_BYTES,1);
    fc_set_u8(PC_MENU_MODE_ENABLED,1);
    enable_button(PC_MENU_MAIN_BUTTONS+8*PC_MENU_BUTTON_BYTES,1);
    show_button(PC_MENU_START_BUTTON,1);
}

void fc_menu_row_mask(int redraw) {
    /* The two status pictures are hidden on local pages. */
    uint32_t first=pc_menu_status_row(0)+PC_MENU_ROW_FLAGS;
    uint32_t second=pc_menu_status_row(1)+PC_MENU_ROW_FLAGS;
    fc_set_u32(first,fc_get_u32(first)|FC_ROW_HIDDEN);
    fc_set_u32(second,fc_get_u32(second)|FC_ROW_HIDDEN);
    if (redraw) fc_menu_redraw();
}

void fc_menu_clear_buttons(uint32_t panel) {
    for (int32_t i=0;i<(int32_t)fc_get_u32(panel+PC_MENU_PANEL_BUTTON_COUNT);i++) {
        uint32_t button=fc_get_u32(panel+PC_MENU_PANEL_BUTTONS)+PC_MENU_BUTTON_BYTES*i;
        fc_set_u32(button+PC_MENU_BUTTON_FLAGS,0);
    }
}

void fc_menu_highlight_map(int campaign,unsigned button) {
    fc_menu_clear_buttons(campaign?PC_MENU_CW_PANEL:PC_MENU_PA_PANEL);
    uint32_t base=campaign?PC_MENU_CW_BUTTONS:PC_MENU_PA_BUTTONS;
    fc_set_u32(base+PC_MENU_BUTTON_BYTES*button+PC_MENU_BUTTON_FLAGS,FC_BUTTON_DOWN);
    /* The caption comes from saved progress even when the caller supplied
       a different highlight. */
    fc_menu_select_row(campaign?PC_MENU_CW_TITLE:PC_MENU_PA_TITLE,
                       (int16_t)fc_get_u16(menu_map_row(campaign)+20));
}

static void draw_panel(uint32_t panel) {
    uint32_t image=graphic(fc_get_u32(panel+8));
    if (image) fc_bitmap_draw(image,fc_get_u32(panel),fc_get_u32(panel+4),0);
    FcMenuCaption caption=(FcMenuCaption)fc_get_u32(panel+PC_MENU_PANEL_CAPTION);
    FcMenuLabel label=fc_menu_label(caption,menu_campaign());
    if (label.graphic) fc_bitmap_draw(graphic(label.graphic),label.x,label.y,0);

    for (int32_t i=0;i<(int32_t)fc_get_u32(panel+PC_MENU_PANEL_BUTTON_COUNT);i++) {
        uint32_t button=fc_get_u32(panel+PC_MENU_PANEL_BUTTONS)+PC_MENU_BUTTON_BYTES*i;
        fc_menu_draw_button(panel,button);
    }
    uint32_t rows=fc_get_u32(panel+PC_MENU_PANEL_ROWS);
    int32_t count=(int32_t)fc_get_u32(panel+PC_MENU_PANEL_ROW_COUNT);
    if (rows) for (int32_t i=0;i<count;i++) fc_menu_draw_row(rows+i*PC_MENU_ROW_BYTES);
}

void fc_menu_redraw(void) {
    fc_session_return_to_menu();
    if (!fc_get_u8(PC_MENU_ACTIVE)) return;
    fc_menu_visibility();
    for (unsigned i=0;i<4;i++) {
        uint32_t panel=fc_get_u32(menu_page()+4*i);
        if (!panel) continue;
        draw_panel(panel);
        if (i==1 || i==2)
            for (unsigned group=0;group<FC_MENU_GROUPS;group++)
                fc_set_u8(PC_MENU_WEAPON_PENDING+pc_menu_weapon_slot(i-1,group),0);
    }
}

static void refresh_row(uint32_t row,uint32_t elapsed) {
    uint32_t flags=fc_get_u32(row+PC_MENU_ROW_FLAGS);
    if (!fc_row_visible(flags)) return;
    if (fc_row_redraw(flags)) {
        fc_menu_draw_row(row);
        fc_set_u32(row+PC_MENU_ROW_FLAGS,fc_get_u32(row+PC_MENU_ROW_FLAGS)&~(unsigned)FC_ROW_DIRTY);
    }
    if (fc_get_u8(row+PC_MENU_ROW_FLAGS)&ROW_ANIMATED) {
        FcMenuAnimation step=fc_menu_animation(fc_get_u32(PC_ROW_REMAINING_MS),elapsed);
        fc_set_u32(PC_ROW_REMAINING_MS,step.advance?FC_MENU_ROW_PERIOD_MS:step.remaining_ms);
        if (step.advance) fc_menu_step_row(row,1);
    }
}

void fc_menu_tick_panels(uint32_t elapsed) {
    for (unsigned i=0;i<4;i++) {
        uint32_t panel=fc_get_u32(menu_page()+4*i);
        if (!panel) continue;
        for (int32_t j=0;j<(int32_t)fc_get_u32(panel+PC_MENU_PANEL_BUTTON_COUNT);j++) {
            uint32_t button=fc_get_u32(panel+PC_MENU_PANEL_BUTTONS)+PC_MENU_BUTTON_BYTES*j;
            if (fc_get_u8(button+PC_MENU_BUTTON_DIRTY)&1) {
                fc_menu_draw_button(panel,button);
                fc_set_u32(button+PC_MENU_BUTTON_DIRTY,fc_get_u32(button+PC_MENU_BUTTON_DIRTY)&~1u);
            }
        }
        uint32_t rows=fc_get_u32(panel+PC_MENU_PANEL_ROWS);
        int32_t count=(int32_t)fc_get_u32(panel+PC_MENU_PANEL_ROW_COUNT);
        if (rows) for (int32_t j=0;j<count;j++) refresh_row(rows+j*PC_MENU_ROW_BYTES,elapsed);
    }
    if (fc_get_u8(PC_MENU_WEAPON_CHANGED))
        for (unsigned i=0;i<2*FC_MENU_GROUPS;i++) fc_set_u8(PC_MENU_WEAPON_PENDING+i,0);
    uint32_t flags=menu_page()+16;
    fc_set_u32(flags,fc_get_u32(flags)&~(unsigned)FC_ROW_DIRTY);
}
