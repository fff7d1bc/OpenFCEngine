/* A complete 8x4 software picture. Check the original packet at draw,
   the painted bytes at unlock, and the same allocation after the flip.
   No desktop, graphics device or installed assets are needed. */
#include "core/play_session.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/rewrite_session_layout.h"
#include "input/desktop_events.h"
#include "platform/display.h"
#include "platform/records.h"
#include "platform/rewrite_display_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include <assert.h>
#include <stdlib.h>

void fc_main_window_init(uint32_t width,uint32_t height);
void fc_display_close_buffers(void);
void fc_packet_setup(void);
void real_submit_view(uint32_t slot);
void fc_test_local_pilots(int focus,int owner);
uint32_t fc_test_display_present(int clear,uint32_t colour);
static const uint8_t *bound,*painted;
static const char *order;
static uint32_t command;
static unsigned point=1,visible=1;
static int hidden,close_on_pump;

static void expect(char c) {
    assert(*order==c);
    ++order;
}
void fc_screen_bind_surface(const uint8_t *pixels,int width,int height,int pitch) {
    expect(pixels?'b':'x');
    if(pixels)assert(width==8 && height==4 && pitch==16);
    bound=pixels;
}
void fc_screen_publish_surface(const uint8_t *pixels,int flip) {
    expect(flip?'f':'p');
    if(flip)assert(pixels==painted && pixels!=bound);
    else assert(pixels==bound);
    bound=pixels;
}
void fc_session_pump(void){expect('s');}
void fc_screen_pump(void){
    expect('i');
    if(close_on_pump)fc_post_close();
}
void fc_redraw_window(void){expect('r');}
void fc_session_window_close(void){
    expect('c');
    assert(fc_get_u8(PC_DISPLAY_FOCUS));
}
void fc_request_exit(void){
    expect('q');
    assert(!fc_get_u8(PC_DISPLAY_FOCUS));
}
void fc_menu_button(unsigned button,int down){(void)button;(void)down;abort();}
void fc_menu_motion(int32_t x,int32_t y){(void)x;(void)y;abort();}
int fc_scene_wide(void){return 0;}
void fc_session_check_pixel_format(void){assert(fc_get_u8(PC_DISPLAY_RGB565)==1);}
_Noreturn void fc_player_fatal(const char *message,...){(void)message;abort();}

void fc_session_draw(uint32_t head) {
    expect('d');
    assert(head && fc_get_u16(command+FC_DRAW_XY)==4*point);
    assert(fc_get_u32(PC_DISPLAY_BACK_BITS));
    assert(!fc_get_u32(PC_DISPLAY_FRONT_BITS));
}
void fc_session_unlock(void) {
    expect('u');
    painted=fc_game_pointer(fc_get_u32(PC_DISPLAY_BACK_BITS));
    assert(fc_get_u16(command+FC_DRAW_XY)==(hidden?4:1)*point);
    assert(fc_get_u32(PC_DISPLAY_BACK_PITCH)==16);
    for(unsigned y=0;y<4;y++)for(unsigned x=0;x<8;x++) {
        unsigned offset=16*y+2*x;
        unsigned pixel=painted[offset]+256*painted[offset+1];
        assert(pixel==((x==visible || x==visible+1) && (y==1 || y==2)?0xf800:0));
    }
}
void fc_session_present(void){
    expect('s');
    assert(!fc_get_u32(PC_DISPLAY_BACK_BITS));
}

/* A map has a full-width HUD and no terrain capture. Each logical view
   still reaches draw and unlock. Only the local point replaces the image. */
static void pair(int focus) {
    fc_test_local_pilots(focus,-1);
    order="dudu";
    for (int view=0;view<2;view++) {
        point=view?5:1;
        hidden=view!=focus;
        if (!hidden) visible=point;
        fc_set_u32(command,1);
        fc_set_u16(command+FC_DRAW_XY,4*point);
        fc_set_u16(command+FC_DRAW_XY+2,4);
        fc_set_u32(FC_DRAW_CURSOR,command+FC_DRAW_PACKET_BYTES);
        real_submit_view((uint32_t)view);
    }
    assert(!*order && !fc_get_u32(FC_DRAW_VIEW_INDEX));
}

int main(void) {
    assert(fc_game_storage_begin());
    fc_main_window_init(8,4);
    fc_set_u32(PC_DISPLAY_REQUEST,4);
    fc_set_u32(pc_display_mode(4)+PC_MODE_WIDTH,8);
    fc_set_u32(pc_display_mode(4)+PC_MODE_HEIGHT,4);
    order="bsri";
    assert(fc_display_setup(8,4,1,0));
    assert(!*order && bound);
    fc_packet_setup();
    command=fc_get_u32(FC_DRAW_RECORDS);
    memset(fc_game_pointer(command),0,FC_DRAW_PACKET_BYTES);
    fc_set_u32(command,1);
    fc_set_u8(command+FC_DRAW_COMMAND,1);
    fc_set_u8(command+FC_DRAW_COLOUR+1,127);
    fc_set_u16(command+FC_DRAW_XY,4);
    fc_set_u16(command+FC_DRAW_XY+2,4);
    fc_set_u32(FC_DRAW_CURSOR,command+FC_DRAW_PACKET_BYTES);
    order="dusf";
    real_submit_view(0);
    const uint8_t *old=bound;
    assert(fc_test_display_present(1,0x3456)==0);
    assert(!*order && bound==painted && old[0]==0x56 && old[1]==0x34);
    fc_set_u8(PC_DISPLAY_SUSPENDED,1);
    assert(fc_test_display_present(1,0)==0 && old[0]==0x56);
    fc_set_u8(PC_DISPLAY_SUSPENDED,0);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_set_u8(PC_SPLIT,1);
    pair(0);
    pair(1);
    fc_test_local_pilots(-1,-1);
    fc_set_u8(PC_SPLIT,0);
    fc_set_u32(PC_PLAYER_COUNT,1);
    order="x";
    fc_display_close_buffers();
    assert(!*order && !bound);
    assert(fc_test_display_present(0,0)==15);
    /* A close during the redraw of the loading card may be the only
       one the window receives. Notify the session and request exit now. */
    close_on_pump=1;
    order="bsricq";
    assert(fc_display_setup(8,4,1,0));
    assert(!*order && bound);
    order="x";
    fc_display_close_buffers();
    assert(!*order && !bound);
    fc_game_storage_end();
    return 0;
}
