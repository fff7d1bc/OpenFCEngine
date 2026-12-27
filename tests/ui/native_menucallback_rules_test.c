/* The wrap direction is intentional. The decrement path wraps on sign,
   and increment compares the new signed word against the bound. */
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "ui/native_menucallback.h"
#include "gameplay/rewrite_session_layout.h"
#include "ui/rewrite_menu_layout.h"

int main(void) {
    const uint16_t bounds[]={0,1,2,3,5,10,INT16_MAX,0x8000,0xffff};
    for (unsigned v=0;v<=UINT16_MAX;v++) {
        unsigned next=(v+1u)&65535u,prev=(v-1u)&65535u;
        int n=(int)(next^0x8000u)-32768;
        for (unsigned i=0;i<sizeof bounds/sizeof *bounds;i++) {
            unsigned count=bounds[i];
            int limit=(int)(count^0x8000u)-32768;
            assert(mc_needs_wrap(next,count,1)==(n>=limit));
            assert(mc_needs_wrap(prev,count,0)==(prev>INT16_MAX));
            assert(mc_wrap(count,1)==0);
            assert(mc_wrap(count,0)==(count?count-1u:65535u));
        }
    }
    assert(PC_MENU_DIFFICULTY_P1+PC_MENU_ROW_CHOICE==0x487cce);
    assert(PC_MENU_DIFFICULTY_P2+PC_MENU_ROW_CHOICE==0x487dae);
    const uint32_t first[]={0x487c48,0x487c5c,0x487c70};
    assert(pc_menu_status_row(0)+PC_MENU_ROW_FLAGS==0x487d20);
    assert(pc_menu_status_row(1)+PC_MENU_ROW_FLAGS==0x487e00);
    for (unsigned i=0;i<3;i++) {
        assert(pc_menu_weapon_icon(0,i)==first[i]);
        assert(pc_menu_weapon_icon(1,i)==first[i]+0xe0);
        assert(pc_menu_weapon_icon(0,i)+PC_MENU_CARD_OFFSET==first[i]+60);
        assert(pc_menu_weapon_shelf(i,0,UINT32_MAX)==0x487610+5*i);
        for (unsigned rank=0;rank<=8;rank++)
            assert(pc_menu_weapon_shelf(i,1,rank)==0x487620+5*(rank*3+i));
    }
    for (unsigned i=0;i<2;i++) {
        assert(mc_media_top(i)==(i?60:64));
        FcMenuLabel left=fc_menu_label(FC_MENU_CAPTION_LEFT,i);
        FcMenuLabel right=fc_menu_label(FC_MENU_CAPTION_RIGHT,i);
        assert(left.graphic==(i?148u:149u) && left.x==6 && left.y==346);
        assert(right.graphic==(i?147u:148u) && right.x==332 && right.y==346);
        assert(!fc_menu_label(FC_MENU_CAPTION_NONE,i).graphic);
        for (unsigned slot=0;slot<(i?8u:6u);slot++)
            assert(pc_menu_map_row(i,slot)==0x488250u+24u*(6*i+slot));
    }
    puts("65536 signed ordinals, 9 limits, 6 weapon rows, 14 map rows");
    return 0;
}
