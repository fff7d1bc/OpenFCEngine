/* The front surface is the host's current picture. Software rendering
   writes into the back surface. Present either swaps them or copies the
   client rectangle while holding both surfaces for session observers. */
#include "display.h"
#include "game_memory.h"
#include "platform/records.h"
#include "rewrite_display_layout.h"
#include "rewrite_display.h"
#include "native_display_policy.h"
#include "core/play_session.h"
#include "fc_screen.h"
#include <string.h>

typedef struct {
    FcSurface view;
    uint32_t base;
} DisplayBuffer;

static DisplayBuffer front,back;
static int32_t screen_width=640,screen_height=480;

static int create_buffer(DisplayBuffer *out,int32_t width,int32_t height) {
    uint32_t size=fc_surface_size(width,height);
    if (!size) return 0;
    /* A point may cover neighboring rows and four-bit spans can write
       one extra pixel. Preserve the original trailing storage. */
    size+=64*1024;
    uint32_t base=fc_game_allocate(size);
    if (!base) return 0;
    uint8_t *pixels=fc_game_pointer(base);
    memset(pixels,0,size);
    *out=(DisplayBuffer){{pixels,width,height,fc_surface_pitch(width)},base};
    return 1;
}

void fc_display_close_buffers(void) {
    fc_set_u8(PC_DISPLAY_ACTIVE,0);
    if (front.base) fc_screen_bind_surface(NULL,0,0,0);
    fc_game_release(back.base);
    fc_game_release(front.base);
    front=back=(DisplayBuffer){0};
    fc_set_u32(PC_DISPLAY_BACK_BITS,0);
    fc_set_u32(PC_DISPLAY_FRONT_BITS,0);
    fc_set_u32(PC_DISPLAY_BACK_PITCH,0);
    fc_set_u32(PC_DISPLAY_FRONT_PITCH,0);
}

int fc_display_open_buffers(int32_t width,int32_t height,int set_mode) {
    int32_t w=set_mode?width:screen_width,h=set_mode?height:screen_height;
    if (!create_buffer(&front,w,h)) return 0;
    if (!create_buffer(&back,width,height)) {
        fc_display_close_buffers();
        return 0;
    }
    screen_width=w;
    screen_height=h;
    fc_set_u8(PC_DISPLAY_RGB565,1);
    fc_set_u32(PC_DISPLAY_FRONT_PITCH,front.view.pitch);
    fc_set_u32(PC_DISPLAY_BACK_PITCH,back.view.pitch);
    fc_screen_bind_surface(front.view.pixels,w,h,front.view.pitch);
    return 1;
}

static int visible(void) {
    return fc_get_u8(PC_DISPLAY_ACTIVE) && !fc_get_u8(PC_DISPLAY_SUSPENDED);
}

void fc_display_lock_back(void) {
    fc_select_software_display();
    if (!visible()) return;
    fc_set_u32(PC_DISPLAY_BACK_PITCH,back.view.pitch);
    fc_set_u32(PC_DISPLAY_BACK_BITS,back.base);
}

void fc_display_unlock_back(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_unlock();
#endif
    fc_select_software_display();
    if (!visible()) return;
    fc_set_u32(PC_DISPLAY_BACK_BITS,0);
    fc_set_u32(PC_DISPLAY_BACK_PITCH,0);
}

void fc_display_fill(uint32_t color) {
    if (!visible()) return;
    fc_surface_fill(&front.view,(uint16_t)color);
    fc_screen_publish_surface(front.view.pixels,0);
}

void fc_display_clear_back(uint32_t color) {
    fc_select_software_display();
    if (visible() && !fc_get_u32(PC_DISPLAY_BACK_BITS)) fc_surface_fill(&back.view,(uint16_t)color);
}

int fc_display_blit(const FcSurface *source,int32_t x,int32_t y,int32_t width) {
    if (!visible()) return 0;
    if (width>0 && source->height>0) {
        x=(int32_t)((uint32_t)x+fc_get_u32(PC_DISPLAY_CLIENT+PC_RECT_LEFT));
        y=(int32_t)((uint32_t)y+fc_get_u32(PC_DISPLAY_CLIENT+PC_RECT_TOP));
        fc_surface_copy(&front.view,x,y,source,(FcSurfaceRect){0,0,width,source->height});
        fc_screen_publish_surface(front.view.pixels,0);
    }
    return 1;
}

static void copy_client(void) {
    fc_display_lock_back();
    fc_set_u32(PC_DISPLAY_FRONT_PITCH,front.view.pitch);
    fc_set_u32(PC_DISPLAY_FRONT_BITS,front.base);
    uint32_t left=fc_get_u32(PC_DISPLAY_REGION+PC_RECT_LEFT),top=fc_get_u32(PC_DISPLAY_REGION+PC_RECT_TOP);
    FcSurfaceRect region={
        (int32_t)fc_get_u32(PC_DISPLAY_SOURCE_X),(int32_t)fc_get_u32(PC_DISPLAY_SOURCE_Y),
        (int32_t)(fc_get_u32(PC_DISPLAY_REGION+PC_RECT_RIGHT)-left),
        (int32_t)(fc_get_u32(PC_DISPLAY_REGION+PC_RECT_BOTTOM)-top)
    };
    fc_surface_copy(&front.view,(int32_t)left,(int32_t)top,&back.view,region);
    fc_screen_publish_surface(front.view.pixels,0);
    fc_set_u32(PC_DISPLAY_FRONT_BITS,0);
    fc_set_u32(PC_DISPLAY_FRONT_PITCH,0);
    fc_display_unlock_back();
}

uint32_t fc_display_present(int clear,uint32_t color) {
    fc_select_software_display();
    FcDisplaySubmission request=fc_display_submit(fc_get_u8(PC_DISPLAY_ACTIVE),
                                                   fc_get_u8(PC_DISPLAY_SUSPENDED),clear);
    if (request.action==FC_DISPLAY_SKIP) return request.code;
#ifdef FC_DESKTOP_PLAYER
    fc_session_present();
#endif
    if (fc_get_u8(PC_DISPLAY_FULL) && !fc_get_u8(PC_DISPLAY_SYSTEM)) {
        DisplayBuffer previous=front;
        front=back;
        back=previous;
        fc_screen_publish_surface(front.view.pixels,1);
    } else if (fc_get_u8(PC_DISPLAY_FOCUS)) {
        copy_client();
    }
    if (request.action==FC_DISPLAY_PRESENT_CLEAR) fc_display_clear_back(color);
    return request.code;
}
