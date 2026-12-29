#include "input/desktop_events.h"
#include <assert.h>

void fc_window_invalidate(void);

int main(void){
    fc_pointer_event(FC_POINTER_MOVE,4,7);
    assert(!fc_desktop_active() && fc_desktop_next().kind==FC_DESKTOP_NONE);
    fc_desktop_begin(640,480);
    assert(fc_desktop_active());
    for(unsigned key=0;key<256;++key){
        fc_keyboard_event(key,1);
        assert(fc_key_bits(key)==0x81);
        if(key>=0xa0 && key<=0xa5)assert(fc_key_bits(0x10+(key-0xa0)/2)&0x80);
        fc_keyboard_event(key,1);
        assert(fc_key_bits(key)==0x81);
        fc_set_held_key(key,0);
        assert(fc_key_bits(key)==1);
        fc_set_held_key(key,1);
        fc_keyboard_event(key,0);
        assert(fc_key_bits(key)==1);
        if(key>=0xa0 && key<=0xa5)assert(!(fc_key_bits(0x10+(key-0xa0)/2)&0x80));
        fc_keyboard_event(key,1);
        fc_keyboard_event(key,0);
        assert(fc_key_bits(key)==0);
    }
    fc_window_invalidate();
    fc_window_invalidate();
    fc_pointer_event(FC_POINTER_MOVE,639,479);
    fc_pointer_event(FC_LEFT_PRESS,640,0);
    assert(fc_key_bits(1)==0x81);
    fc_pointer_event(FC_LEFT_RELEASE,0,-1);
    assert(fc_key_bits(1)==1);
    int x,y;
    fc_pointer_position(&x,&y);
    assert(x==0 && y==-1);
    const unsigned press[]={FC_LEFT_PRESS,FC_RIGHT_PRESS,FC_MIDDLE_PRESS};
    const unsigned button[]={1,4,2};
    for(unsigned i=0;i<3;i++){
        fc_pointer_event(press[i],50,67);
        assert(fc_key_bits(1u<<i)&128);
        fc_pointer_event(press[i]+1,50,67);
        assert(!(fc_key_bits(1u<<i)&128));
    }
    FcDesktopEvent e=fc_desktop_next();
    assert(e.kind==FC_DESKTOP_MOTION && e.x==639 && e.y==479);
    for(unsigned i=0;i<3;i++){
        e=fc_desktop_next();
        assert(e.kind==FC_DESKTOP_BUTTON && e.button==button[i] && e.down);
        e=fc_desktop_next();
        assert(e.kind==FC_DESKTOP_BUTTON && e.button==button[i] && !e.down);
    }
    assert(fc_desktop_next().kind==FC_DESKTOP_REDRAW);
    assert(fc_desktop_next().kind==FC_DESKTOP_NONE);
    for(int i=0;i<4096;i++)fc_pointer_event(FC_POINTER_MOVE,i%640,3);
    fc_post_close();
    fc_post_close();
    fc_pointer_event(FC_POINTER_MOVE,0,0);
    for(int i=4096-1023;i<4096;i++){
        e=fc_desktop_next();
        assert(e.kind==FC_DESKTOP_MOTION && e.x==i%640 && e.y==3);
    }
    assert(fc_desktop_next().kind==FC_DESKTOP_CLOSE);
    assert(fc_desktop_next().kind==FC_DESKTOP_NONE);
    return 0;
}
