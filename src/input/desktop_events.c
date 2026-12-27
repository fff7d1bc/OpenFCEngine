#include "desktop_events.h"

/* Gameplay samples held state directly. The menu takes motion and button
   changes in arrival order, including events posted while handling a click.
   Deliver a redraw only once all waiting input has been consumed. */
enum { FC_PENDING_EVENTS=1024, FC_PRESSED=0x80, FC_TOGGLED=1 };
static struct {
    uint8_t keys[256];
    int width,height,x,y;
    unsigned head,count;
    int dirty,closing;
    FcDesktopEvent pending[FC_PENDING_EVENTS];
} desktop;

void fc_desktop_begin(int width,int height) {
    desktop.width=width;
    desktop.height=height;
    desktop.count=desktop.head=0;
    desktop.dirty=desktop.closing=0;
}

int fc_desktop_active(void) {
    return desktop.width>0 && desktop.height>0;
}

static void enqueue(FcDesktopEvent event) {
    if(!fc_desktop_active() || desktop.closing)return;
    if(desktop.count==FC_PENDING_EVENTS){
        desktop.head=(desktop.head+1)%FC_PENDING_EVENTS;
        desktop.count--;
    }
    desktop.pending[(desktop.head+desktop.count)%FC_PENDING_EVENTS]=event;
    desktop.count++;
}

void fc_post_close(void) {
    if(!fc_desktop_active())return;
    enqueue((FcDesktopEvent){.kind=FC_DESKTOP_CLOSE});
    desktop.closing=1;
}

void fc_window_invalidate(void) {
    if(fc_desktop_active())desktop.dirty=1;
}

FcDesktopEvent fc_desktop_next(void) {
    if(desktop.count){
        FcDesktopEvent event=desktop.pending[desktop.head];
        desktop.head=(desktop.head+1)%FC_PENDING_EVENTS;
        desktop.count--;
        return event;
    }
    if(desktop.dirty && !desktop.closing){
        desktop.dirty=0;
        return (FcDesktopEvent){.kind=FC_DESKTOP_REDRAW};
    }
    return (FcDesktopEvent){.kind=FC_DESKTOP_NONE};
}

uint8_t fc_key_bits(uint32_t key) {
    return desktop.keys[(uint8_t)key];
}

void fc_set_held_key(uint32_t key,int down) {
    uint8_t *state=&desktop.keys[(uint8_t)key];
    *state=(*state&FC_TOGGLED)|(down?FC_PRESSED:0);
}

void fc_keyboard_event(uint32_t key,int down) {
    key=(uint8_t)key;
    if(down && !(desktop.keys[key]&FC_PRESSED))desktop.keys[key]^=FC_TOGGLED;
    fc_set_held_key(key,down);
    /* Left/right Shift, Control and Alt feed the generic binding too. */
    if(key>=0xa0 && key<=0xa5)fc_set_held_key(0x10+(key-0xa0)/2,down);
}

void fc_pointer_position(int *x,int *y) {
    *x=desktop.x;
    *y=desktop.y;
}

void fc_pointer_event(uint32_t action,int x,int y) {
    desktop.x=x;
    desktop.y=y;
    FcDesktopEvent event={.kind=FC_DESKTOP_MOTION,.x=x,.y=y};
    /* Controls bindings number right and middle differently from menu
       commands. Both use a left button with value one. */
    unsigned key;
    switch(action){
    case FC_POINTER_MOVE: key=0; break;
    case FC_LEFT_PRESS: case FC_LEFT_RELEASE: key=1; event.button=1; break;
    case FC_RIGHT_PRESS: case FC_RIGHT_RELEASE: key=2; event.button=4; break;
    case FC_MIDDLE_PRESS: case FC_MIDDLE_RELEASE: key=4; event.button=2; break;
    default: return;
    }
    if(key){
        event.kind=FC_DESKTOP_BUTTON;
        event.down=action==FC_LEFT_PRESS || action==FC_RIGHT_PRESS || action==FC_MIDDLE_PRESS;
        if(event.down)desktop.keys[key]^=FC_TOGGLED;
        fc_set_held_key(key,event.down);
    }
    if(x>=0 && x<desktop.width && y>=0 && y<desktop.height)enqueue(event);
}
