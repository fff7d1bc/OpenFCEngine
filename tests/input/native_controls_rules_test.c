#include <assert.h>
#include <string.h>
#include "input/native_action.h"
#include "input/pad_layout.h"
#include "input/rewrite_input_layout.h"

/* Compare both presets with the same Rust mapper used for gameplay. */
uint32_t probe_pad_bindings(fc_pad_layout layout,uint32_t held,int results);
static uint32_t buttons(const fc_pad_layout *layout,uint32_t held) {
    return probe_pad_bindings(*layout,held,0);
}
static uint32_t board(const fc_pad_layout *layout,uint32_t held) {
    return probe_pad_bindings(*layout,held,1);
}

static void check_polls(void) {
    /* Published bit numbers and their destinations at the player. */
    const unsigned published[]={30,31,29,28,27,26,25,24,22,19,20,21,23,18,16};
    const unsigned player[]={30,31,29,28,26,22,24,27,25,19,20,21,23,18,16};
    assert(PC_INPUT_PLAYERS==2 && pc_input_word(0)==0x511f38 && pc_input_word(1)==0x511f3c);
    assert(PC_KEY_ESCAPE==0x48afa0 && PC_BINDING_BYTES==8);
    assert(PC_PRESET_ROWS==15 && PC_LIVE_ROWS==16);
    for (unsigned player=0;player<2;player++) {
        for (unsigned preset=0;preset<3;preset++)
            assert(pc_key_preset(player,preset)==(player?0x48b120u:0x48afb8u)+120*preset);
        for (unsigned row=0;row<16;row++)
            assert(pc_key_row(player,row)==(player?0x511ca0u:0x511c20u)+8*row);
    }
    for (uint32_t m=0;m<65536;m++) {
        uint32_t buttons=(m<<16)|0xffffu,expected=0;
        for (unsigned i=0;i<15;i++)
            if (buttons&(1u<<published[i])) expected|=1u<<player[i];
        assert(fc_actor_actions(buttons)==expected);
    }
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
            assert(buttons(&layout,1u<<slot)==(1u<<saved[action].bit));
            assert(!buttons(&layout,4095u^(1u<<slot)));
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
            assert(buttons(&layout,held)==expected);
            uint32_t result=(held&(1u<<11)) ? FC_INPUT_MAP :
                            (held&(1u<<8)) ? FC_INPUT_CAMERA : 0;
            assert(board(&layout,held)==result);
        }
        assert(fc_pad_unbind(&layout,3) && buttons(&layout,1u<<11)==0);
        assert(!board(&layout,1u<<11));
        assert(fc_pad_bind(&layout,3,10) && buttons(&layout,1u<<10)==0x80000);
        assert(board(&layout,1u<<10)==FC_INPUT_MAP);
        assert(fc_pad_bind(&layout,3,8) && board(&layout,1u<<8)==FC_INPUT_MAP);
        assert(board(&layout,1u<<10)==FC_INPUT_CAMERA);
        assert(fc_pad_unbind(&layout,3) && board(&layout,1u<<8)==FC_INPUT_CAMERA);
        assert(buttons(&layout,1u<<9)==0);
    }
}

int main(void) {
    check_polls();
    check_saved_bindings();
    check_layouts();
}
