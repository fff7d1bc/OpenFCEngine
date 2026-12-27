/* Changing the PC software mode keeps the output window and HD options
   intact. Window messages can draw as soon as the surfaces are active. */
#include "ui/rewrite_menu_layout.h"
#include "display.h"
#include "software_modes.h"
#include "native_display_policy.h"
#include "rewrite_display_layout.h"
#include "game_window.h"
#include "window_events.h"
#include "platform/fc_screen.h"
#include "platform/records.h"
#include "rewrite_display.h"

static int has_800;

static void measure_desktop(void) {
    int width=0,height=0;
    (void)fc_screen_desktop(&width,&height);
    has_800=fc_software_has_800(width,height);
}

void fc_display_pick_resolution(void) {
    fc_set_u32(PC_DISPLAY_REQUEST,fc_software_resolution(fc_get_u32(PC_DISPLAY_REQUEST),has_800));
}

static void set_rect(uint32_t address,uint32_t left,uint32_t top,uint32_t right,uint32_t bottom) {
    fc_set_u32(address+PC_RECT_LEFT,left);
    fc_set_u32(address+PC_RECT_TOP,top);
    fc_set_u32(address+PC_RECT_RIGHT,right);
    fc_set_u32(address+PC_RECT_BOTTOM,bottom);
}

void fc_display_update_client(void) {
    fc_select_software_display();
    if (!fc_get_u8(PC_DISPLAY_ACTIVE) || fc_get_u8(PC_DISPLAY_SUSPENDED)) return;
    uint32_t width=fc_get_u32(PC_DISPLAY_WIDTH),height=fc_get_u32(PC_DISPLAY_HEIGHT);
    int full=fc_get_u8(PC_DISPLAY_FULL);
    if (!full) {
        fc_set_u32(PC_DISPLAY_SOURCE_Y,0);
        fc_set_u32(PC_DISPLAY_SOURCE_X,0);
        if (width>FC_WORK_WIDTH) width=FC_WORK_WIDTH;
        if (height>FC_WORK_HEIGHT) height=FC_WORK_HEIGHT;
    }
    set_rect(PC_DISPLAY_CLIENT,0,0,width,height);
    if (full && !fc_get_u8(PC_MENU_ACTIVE)) {
        uint32_t row=pc_display_mode(fc_get_u32(PC_DISPLAY_REQUEST));
        uint32_t x=fc_get_u32(PC_DISPLAY_LEFT),y=fc_get_u32(PC_DISPLAY_TOP);
        set_rect(PC_DISPLAY_REGION,x,y,fc_display_last_pixel(x,fc_get_u32(row+PC_MODE_WIDTH)),
                 fc_display_last_pixel(y,fc_get_u32(row+PC_MODE_HEIGHT)));
    } else {
        set_rect(PC_DISPLAY_REGION,0,0,width,height);
    }
}

int fc_display_setup(uint32_t width,uint32_t height,uint8_t full,uint8_t system) {
    if (!width) {
        width=fc_get_u32(PC_DISPLAY_WIDTH);
        height=fc_get_u32(PC_DISPLAY_HEIGHT);
    }
    fc_display_close_buffers();
    fc_set_u8(PC_DISPLAY_SYSTEM,system);
    if (!fc_display_open_buffers((int32_t)width,(int32_t)height,full)) return 0;
    fc_set_u8(PC_DISPLAY_FULL,full);
    fc_set_u32(PC_DISPLAY_WIDTH,width);
    fc_set_u32(PC_DISPLAY_HEIGHT,height);
    fc_set_u32(PC_DISPLAY_DEPTH,16);
    fc_set_u8(PC_DISPLAY_ACTIVE,1);
    fc_display_update_client();
    /* The window keeps the entire client area after setup, even while
       suspended. The source rectangle used for copying stays clipped. */
    set_rect(PC_DISPLAY_CLIENT,0,0,width,height);
    fc_window_invalidate();
    (void)fc_poll_quit();
    return 1;
}

int fc_display_select(uint8_t full) {
    uint32_t requested=fc_get_u32(PC_DISPLAY_REQUEST);
    FcDisplayWindowMode mode=fc_display_window_mode(requested,FC_WINDOW_MODE);
    uint32_t row=pc_display_mode(full?requested:mode.index);
    if (full) {
        fc_set_u32(PC_DISPLAY_TOP,0);
        fc_set_u32(PC_DISPLAY_LEFT,0);
    }
    int success=fc_display_setup(fc_get_u32(row+PC_MODE_WIDTH),fc_get_u32(row+PC_MODE_HEIGHT),full,1);
    return fc_display_mode_accepted(full || mode.limited,(uint32_t)success);
}

uint32_t fc_display_start(void) {
    fc_select_software_display();
    measure_desktop();
    if (fc_get_u8(PC_DISPLAY_ACTIVE)) return FC_DISPLAY_OK;
    return fc_display_setup(640,480,fc_get_u8(PC_DISPLAY_FULL),1)?FC_DISPLAY_OK:FC_DISPLAY_ERROR;
}

uint32_t fc_display_status(void) {
    fc_select_software_display();
    return fc_get_u8(PC_DISPLAY_ACTIVE)?FC_DISPLAY_OK:FC_DISPLAY_ERROR;
}

void fc_display_bars(void) {
    if ((fc_get_u32(PC_DISPLAY_LEFT) || fc_get_u32(PC_DISPLAY_TOP)) && !fc_get_u32(PC_DISPLAY_RENDERER))
        fc_display_fill(0);
}
