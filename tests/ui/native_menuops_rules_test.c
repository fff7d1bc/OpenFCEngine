/* Arithmetic domain checks independent of the sparse guest transport. */
#include "ui/native_menuops.h"
#include "gameplay/rewrite_session_layout.h"
#include "ui/rewrite_menu_layout.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    for (unsigned index=0;index<256;index++) {
        int signed_index=index<128?(int)index:(int)index-256;
        assert(mo_row_address(0x488250,index)==(uint32_t)(0x488250+24*signed_index));
        assert(mo_row_address(0x4882e0,index+0x100)==(uint32_t)(0x4882e0+24*signed_index));
        assert(mo_low(0xabe63155,0x9100+index)==0xabe63100+index);
        for (unsigned mask=0;mask<256;mask++) {
            uint32_t held=index|0x80000000u;
            assert(mo_change_buttons(held,mask,0x100)==held-(index&mask));
            assert(mo_change_buttons(held,mask,1)==held+(mask&~index));
            unsigned code=256*index+mask;
            assert(mo_low_half(0x8cdf69ca,0x10000+code)==0x8cdf0000+code);
        }
    }
    for (unsigned i=0;i<6;i++) {
        unsigned slot=pc_menu_weapon_slot(i/3,i%3);
        assert(pc_menu_weapon_icon_pointer(slot)==0x488988+4*i);
        assert(PC_MENU_WEAPON_PENDING+slot==0x499ab0+i);
    }
    assert(PC_MENU_WEAPON_CHANGED==0x499ab8);
    puts("65536 input combinations, 512 signed map rows and 6 gear slots");
    return 0;
}
