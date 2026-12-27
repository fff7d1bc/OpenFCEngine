/* Rules tested without a window or game data. */
#include "ui/native_frontsvc.h"
#include <assert.h>

static void check_buttons(void) {
    for (uint32_t type=0;type<=5;type++)
        for (uint32_t flags=0;flags<16;flags++)
            for (int inside=0;inside<=1;inside++)
                for (int down=0;down<=1;down++) {
                    FcMenuButtonState state=fc_menu_button_step(type,flags,4,5,inside,down);
                    if (flags&(FC_BUTTON_DISABLED|FC_BUTTON_HIDDEN)) {
                        assert(state.flags==flags && state.choice==4 && !state.activate);
                        continue;
                    }
                    int held=!!(flags&FC_BUTTON_DOWN);
                    if (!inside) {
                        assert(state.flags==(type<4?0:flags));
                        assert(state.choice==4 && !state.activate);
                        continue;
                    }
                    int pressed=type==0 || type==3?down:type==1 || type==4?held || down:held;
                    int hover=type<4 || (flags&FC_BUTTON_HOVER);
                    assert(state.flags==(unsigned)(pressed+2*hover));
                    int selector=type==3 && !held && down;
                    assert(state.choice==(selector?0:4));
                    assert(state.activate==(selector || ((type==1 || type==4) && down) ||
                                            (type==0 && held && !down)));
                }
    FcMenuButtonState edge=fc_menu_button_step(3,0,32767,5,1,1);
    assert(edge.choice==4 && edge.activate);
}

int main(void) {
    check_buttons();
    for (unsigned flags=0;flags<256;flags++) {
        static const enum FcButtonFace faces[]={FC_FACE_NORMAL,FC_FACE_HELD,FC_FACE_HOVER,FC_FACE_HELD};
        assert(fc_button_face(flags)==faces[flags%4]);
        assert(fc_row_visible(flags)==!(flags&4));
        assert(fc_row_redraw(flags)==(!!(flags&1) && !(flags&4)));
        assert(fc_button_tracks_hover(flags)==(flags<4));
    }
    assert(!fc_button_tracks_hover((unsigned)-1));
    assert(!fc_menu_unlocked(1,3,3));
    assert(fc_menu_unlocked(1,2,3));
    assert(!fc_menu_unlocked(0,9,0));
    assert(fc_menu_unlocked(0,10,0));
    assert(fc_menu_cycle(5,5)==0);
    assert(fc_menu_cycle(0,5)==0);
    assert(fc_menu_cycle(2,5)==2);
    assert(fc_menu_cycle(-32768,5)==4);
    assert(fc_menu_cycle(-1,0)==65535);
    const unsigned missing[]={4,1,5};
    for (unsigned slot=0;slot<3;slot++) {
        unsigned seen=0;
        assert(fc_menu_item_row[slot][missing[slot]]==-1);
        for (unsigned choice=0;choice<5;choice++) {
            unsigned id=fc_menu_item_id[slot][choice]-16*slot;
            assert(id<6 && !(seen & (1u<<id)));
            seen|=1u<<id;
            assert(fc_menu_item_row[slot][id]==(int)choice);
        }
        assert(seen==(63u^(1u<<missing[slot])));
    }
    return 0;
}
