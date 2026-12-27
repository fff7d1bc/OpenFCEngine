#include "ui/local_play.h"
#include <assert.h>

int main(void) {
    unsigned char names[64];
    memset(names,0xa5,sizeof names);
    fc_local_names(names,"Player2\0Player1");
    assert(!memcmp(names,"Player1",8));
    assert(!memcmp(names+31,"Player2",8));
    for (unsigned i=8;i<31;i++) assert(names[i]==0xa5);
    for (unsigned i=39;i<64;i++) assert(names[i]==0xa5);
    for (unsigned mode=0;mode<256;mode++) {
        assert(fc_local_page(mode,1)==(mode?PC_MENU_CW_SOLO:PC_MENU_PA_SOLO));
        assert(fc_local_page(mode,2)==(mode?PC_MENU_CW_TWO:PC_MENU_PA_TWO));
    }
    for (uint64_t i=0;i<61;i++) for (int j=-1050;j<=1050;j++) {
        uint32_t sample=(uint32_t)((i<<32)/60u)+(uint32_t)j;
        uint32_t scaled=(uint32_t)((uint64_t)sample*60);
        assert(fc_notice_ticks(sample)==scaled/1000u);
    }
    return 0;
}
