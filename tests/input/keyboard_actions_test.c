#include "input/keyboard_actions.h"
#include "input/rewrite_input_layout.h"
#include <assert.h>

static uint8_t keys[256],order[16];
static unsigned count;
static uint8_t key(uint32_t code) {
    assert(count<sizeof order);
    order[count++]=(uint8_t)code;
    return keys[(uint8_t)code];
}

static void bindings(void) {
    static const uint32_t by_slot[]={
        FC_INPUT_FORWARD,FC_INPUT_BACKWARD,FC_INPUT_TURN_RIGHT,FC_INPUT_TURN_LEFT,
        FC_BUTTON_GUN,FC_BUTTON_USE,FC_BUTTON_SPECIAL,FC_BUTTON_JUMP,FC_INPUT_MAP,
        FC_INPUT_CAMERA,FC_INPUT_STEP_LEFT,FC_INPUT_STEP_RIGHT,FC_BUTTON_HEAVY,
        FC_INPUT_CHANGE_TARGET,FC_INPUT_ESCAPE
    };
    static const uint8_t scan[]={0,1,2,3,4,12,6,7,5,8,10,11,13,9,14};
    uint32_t pairs[2*PC_LIVE_ROWS]={0};
    for (unsigned i=0;i<15;i++) pairs[i*2+1]=i;
    for (unsigned mask=0;mask<32768;mask++) {
        uint32_t expected=0;
        for (unsigned i=0;i<15;i++) {
            keys[i]=(mask&(1u<<i)) ? 0x80 : 1;
            if (mask&(1u<<i)) expected|=by_slot[i];
        }
        count=0;
        assert(fc_keyboard_actions(pairs,pairs+28,key)==expected && count==15);
        for (unsigned i=0;i<15;i++) assert(order[i]==scan[i]);
    }
    pairs[0]=1;
    pairs[2]=2;
    count=0;
    assert(!(fc_keyboard_actions(pairs,pairs+28,key)&(FC_INPUT_FORWARD|FC_INPUT_BACKWARD)));
    assert(count==13);
    for (unsigned i=0;i<15;i++) keys[i]=0;
    pairs[4*2+1]=pairs[6*2+1]=300;
    keys[44]=0x81;
    count=0;
    assert(fc_keyboard_actions(pairs,pairs+28,key)==(FC_BUTTON_GUN|FC_BUTTON_SPECIAL));
}

static unsigned shortcut(FcShortcutKeys *s,unsigned held,int modifier) {
    keys[FC_VK_F10]=modifier?0x80:0;
    for(unsigned i=0;i<6;i++) keys[FC_VK_F1+i]=(held&(1u<<i))?0x80:0;
    count=0;
    unsigned result=fc_keyboard_shortcut(s,key);
    assert(count==7 && order[0]==FC_VK_F10);
    for(unsigned i=0;i<6;i++) assert(order[i+1]==FC_VK_F1+i);
    return result;
}

int main(void) {
    bindings();
    for(unsigned mask=0;mask<64;mask++) {
        unsigned last=0;
        for(unsigned i=0;i<6;i++) if (mask&(1u<<i)) last=i+1;
        FcShortcutKeys s={0};
        assert(!shortcut(&s,mask,0));
        assert(!shortcut(&s,mask,1));
        assert(!shortcut(&s,0,1));
        assert(!shortcut(&s,0,1));
        assert(shortcut(&s,mask,1)==last);
        assert(!shortcut(&s,mask,1));
        s=(FcShortcutKeys){0};
        assert(shortcut(&s,mask,1)==last);
    }
    return 0;
}
