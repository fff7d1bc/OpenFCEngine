#include "core/play_session.h"
#include "input/desktop_events.h"
#include "platform/records.h"
#include "platform/rewrite_display_layout.h"
#include "platform/window_events.h"
#include "ui/rewrite_menu_layout.h"
#include <assert.h>
int fc_poll_quit(void);
void fc_main_window_init(uint32_t width,uint32_t height);
void fc_window_invalidate(void);

static const char *order;
static int recorded_close,live_close;
static void expect(char event) {
    assert(*order==event);
    ++order;
}
void fc_session_pump(void) {
    expect('s');
    if(recorded_close)fc_post_close();
}
void fc_screen_pump(void) {
    expect('p');
    if(live_close)fc_post_close();
}
void fc_session_window_close(void) {
    expect('c');
    assert(fc_get_u8(PC_DISPLAY_FOCUS)==1);
}
void fc_request_exit(void) {
    expect('x');
    assert(!fc_get_u8(PC_DISPLAY_FOCUS));
}
void fc_menu_button(unsigned button,int down) {
    expect('b');
    assert(button==1 && down);
    fc_pointer_event(FC_POINTER_MOVE,8,7);
    fc_pointer_event(FC_LEFT_RELEASE,8,7);
    fc_window_invalidate();
}
void fc_menu_motion(int32_t x,int32_t y) {
    expect('m');
    assert(x==8 && y==7);
    /* This callback takes the menu down before the release arrives. */
    fc_set_u8(PC_MENU_ACTIVE,0);
}
void fc_redraw_window(void) { expect('r'); }

static void start(const char *events) {
    order=events;
    fc_main_window_init(640,480);
    assert(fc_get_u8(PC_DISPLAY_FOCUS)==1);
}

int main(void) {
    assert(fc_game_storage_begin());
    for(recorded_close=0;recorded_close<=1;++recorded_close) {
        for(live_close=0;live_close<=1;++live_close) {
            start(recorded_close?"sc":live_close?"spc":"sp");
            assert(fc_poll_quit()==(recorded_close||live_close));
            assert(!*order);
            start(recorded_close?"scx":live_close?"spcx":"sp");
            fc_process_events();
            assert(!*order);
        }
    }
    recorded_close=live_close=0;
    start("sbmrp");
    fc_set_u8(PC_MENU_ACTIVE,1);
    fc_pointer_event(FC_LEFT_PRESS,5,2);
    fc_process_events();
    assert(!*order);
    fc_game_storage_end();
    return 0;
}
