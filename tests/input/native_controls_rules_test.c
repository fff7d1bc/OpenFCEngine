#include <assert.h>
#include <string.h>
#include "input/native_controls.h"
#include "gameplay/player/native_locomotion.h"
#include "input/pad_policy.h"
#include "input/rewrite_input_layout.h"

static void check_polls(void) {
    /* Physical binding indices, published bit numbers, and destinations
       at the input consumer. The final poll uses the shared key table. */
    const unsigned bindings[]={0,1,2,3,4,12,6,7,5,8,10,11,13,9,0};
    const unsigned published[]={30,31,29,28,27,26,25,24,22,19,20,21,23,18,16};
    const unsigned player[]={30,31,29,28,26,22,24,27,25,19,20,21,23,18,16};
    assert(PC_INPUT_PLAYERS==2 && pc_input_word(0)==0x511f38 && pc_input_word(1)==0x511f3c);
    assert(FC_INPUT_POLLS==15 && FC_PERSONAL_BINDINGS==14);
    assert(PC_KEY_ESCAPE==0x48afa0 && PC_BINDING_BYTES==8);
    assert(PC_PRESET_ROWS==FC_PERSONAL_BINDINGS+1 && PC_LIVE_ROWS==16);
    for (unsigned player=0;player<2;player++) {
        for (unsigned preset=0;preset<3;preset++)
            assert(pc_key_preset(player,preset)==(player?0x48b120u:0x48afb8u)+120*preset);
        for (unsigned row=0;row<16;row++)
            assert(pc_key_row(player,row)==(player?0x511ca0u:0x511c20u)+8*row);
    }
    for (unsigned i=0;i<15;i++) {
        FcBindingPoll p=fc_binding_poll(i);
        assert(p.slot==bindings[i] && p.action==(1u<<published[i]));
    }
    for (uint32_t m=0;m<65536;m++) {
        uint32_t buttons=(m<<16)|0xffffu,expected=0;
        for (unsigned i=0;i<15;i++)
            if (buttons&(1u<<published[i])) expected|=1u<<player[i];
        assert(fc_actor_actions(buttons)==expected);
    }
    for (unsigned i=0;i<256;i++) {
        assert(fc_shortcut_transition(i,0)==(i==1?2:0));
        assert(fc_shortcut_transition(i,1)==(i?1:3));
    }
    const int32_t values[]={INT32_MIN,-1,0,1,INT32_MAX};
    for (unsigned axis=0;axis<8;axis++)
        for (unsigned i=0;i<5;i++)
            assert(fc_axis_pressed(values[i],axis)==(axis%2?i>2:i<2));
}

static void check_saved_bindings(void) {
    /* A byte in an existing profile must still identify the same menu
       label and gameplay bit, regardless of which control carries it. */
    const struct { const char *name; unsigned bit; } saved[]={
        {"ACTION",22},{"JUMP",24},{"FIRE HEAVY",26},{"MAP",19},
        {"STRAFE LEFT",20},{"STRAFE RIGHT",21},{"FIRE SPECIAL",25},
        {"FIRE GUN",27},{"CAMERA",18},{"CHANGE TARGET",23}
    };
    assert(FC_PAD_CONTROLS==12 && FC_PAD_ACTIONS==sizeof saved/sizeof *saved);
    for (unsigned action=0;action<FC_PAD_ACTIONS;action++) {
        assert(!strcmp(fc_pad_action_name(action),saved[action].name));
        for (unsigned slot=0;slot<12;slot++) {
            fc_pad_layout layout=FC_PAD_LAYOUT_DEFAULT;
            memset(layout.binding,255,sizeof layout.binding);
            layout.binding[slot]=action;
            assert(fc_pad_valid(&layout));
            assert(fc_pad_buttons(&layout,1u<<slot)==(1u<<saved[action].bit));
            assert(!fc_pad_buttons(&layout,4095u^(1u<<slot)));
        }
    }
    assert(!strcmp(fc_pad_action_name(255),"UNUSED"));
}

static void check_layouts(void) {
    const fc_pad_layout layouts[]={FC_PAD_LAYOUT_DEFAULT,FC_PAD_LAYOUT_CLASSIC};
    const unsigned bits[][12]={{22,24,26,23,20,21,25,27,18,0,0,19},
                               {26,25,27,24,22,23,20,21,18,0,0,19}};
    for (unsigned preset=0;preset<2;preset++) {
        fc_pad_layout layout=layouts[preset];
        for (unsigned held=0;held<4096;held++) {
            uint32_t expected=0;
            for (unsigned i=0;i<12;i++)
                if (bits[preset][i] && (held&(1u<<i))) expected|=1u<<bits[preset][i];
            assert(fc_pad_buttons(&layout,held)==expected);
            uint32_t result=(held&(1u<<11)) ? FC_INPUT_MAP :
                            (held&(1u<<8)) ? FC_INPUT_CAMERA : 0;
            assert(fc_pad_board_action(&layout,held)==result);
        }
        assert(fc_pad_unbind(&layout,3) && fc_pad_buttons(&layout,1u<<11)==0);
        assert(!fc_pad_board_action(&layout,1u<<11));
        assert(fc_pad_bind(&layout,3,10) && fc_pad_buttons(&layout,1u<<10)==0x80000);
        assert(fc_pad_board_action(&layout,1u<<10)==FC_INPUT_MAP);
        assert(fc_pad_bind(&layout,3,8) && fc_pad_board_action(&layout,1u<<8)==FC_INPUT_MAP);
        assert(fc_pad_board_action(&layout,1u<<10)==FC_INPUT_CAMERA);
        assert(fc_pad_unbind(&layout,3) && fc_pad_board_action(&layout,1u<<8)==FC_INPUT_CAMERA);
        assert(fc_pad_buttons(&layout,1u<<9)==0);
    }
    for (unsigned i=0;i<16;i++)
        assert(fc_directions(i&1,i&2,i&4,i&8)==(i<<28));
}

static void check_starts(void) {
    enum FcPadGate state=fc_pad_transition(ARMED,1,FC_PAD_SETUP,FC_PAD_MENU,0);
    assert(state==MOVEMENT_ONLY);
    state=fc_pad_transition(state,1,FC_PAD_MENU,FC_PAD_LOADING,0);
    assert(state==MOVEMENT_ONLY);
    assert(fc_pad_transition(state,1,FC_PAD_LOADING,FC_PAD_PLAY,1)==MOVEMENT_ONLY);
    assert(fc_pad_transition(ARMED,1,FC_PAD_PLAY,FC_PAD_PLAY,1)==MOVEMENT_ONLY);
    assert(fc_pad_transition(ARMED,1,FC_PAD_PANEL,FC_PAD_PLAY,1)==WAIT_NEUTRAL);
    assert(fc_pad_transition(ARMED,1,FC_PAD_LOADING,FC_PAD_PLAY,0)==WAIT_NEUTRAL);
    assert(fc_pad_transition(ARMED,0,FC_PAD_MENU,FC_PAD_PLAY,1)==WAIT_NEUTRAL);
    assert(fc_pad_transition(WAIT_NEUTRAL,1,FC_PAD_MENU,FC_PAD_PLAY,1)==WAIT_NEUTRAL);
}

static void check_confirmation(void) {
    for (int navigate=0;navigate<2;navigate++) {
        enum FcPadConfirm first=fc_pad_confirm(FC_CONFIRM_RELEASED,1,navigate);
        assert(first==(navigate?FC_CONFIRM_RETURN:FC_CONFIRM_CLICK));
        assert(fc_pad_confirm(first,1,navigate)==first);
        assert(fc_pad_confirm(first,1,!navigate)==first);
        assert(fc_pad_confirm(first,0,navigate)==FC_CONFIRM_RELEASED);
        assert(fc_pad_confirm(first,0,!navigate)==FC_CONFIRM_RELEASED);
        assert(fc_pad_confirm(FC_CONFIRM_RELEASED,0,navigate)==FC_CONFIRM_RELEASED);
    }
}

static void check_motion(void) {
    /* Walk and hover disagree about jump priority. Turning while jumping
       also changes the hover event that is actually sent to the actor. */
    const unsigned turn[]={0,32,64,64};
    const unsigned step[][4]={{0,7,8,8},{0,5,6,6}};
    const unsigned travel[][4]={{0,3,4,3},{0,1,2,1}};
    for (uint32_t i=0;i<65536;i++) {
        const unsigned slow=(i>>9)&1,jump=(i>>11)&1;
        const unsigned forward=i>>14,strafe=(i>>4)&3,steer=turn[(i>>12)&3];
        unsigned walk=step[slow][strafe];
        if (slow && jump) walk=9;
        if (forward) walk=travel[slow][forward];
        unsigned hover=(jump?19:walk)+steer;
        FcMotionCommand result=fc_hover_command(i<<16);
        assert(fc_walk_request(i<<16)==walk+steer);
        assert(result.intent==hover);
        assert(result.event==(hover==0?40:hover==19?42:41));
    }
}

int main(void) {
    check_polls();
    check_saved_bindings();
    check_layouts();
    check_starts();
    check_confirmation();
    check_motion();
}
