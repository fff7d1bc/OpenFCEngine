/* Independent closed-form checks for the software bank trajectory
   and for the low-byte and metric operations shared with desktop setup. */
#include "platform/native_displaydrv.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    for (unsigned i=0;i<65536;i++) {
        uint32_t previous=0x5ca10000u|i;
        uint32_t next=0x6dadfe00u|(i>>8);
        assert(drv_low(previous,next)==0x5ca10000u+256u*(i>>8)+(i>>8));
        uint32_t flags=previous;
        uint32_t bpp=di_desktop_bits(i,65537,&flags);
        assert(bpp==65537u*i);
        assert(flags==((previous&~0x801u)|(i>32767?0x801u:0)));
    }
    const uint32_t cases[][4]={
        {8,2,16,0},{16,2,32,0},{UINT32_MAX,2,0xfffffffeu,0},
        {0x40000000u,2,0x80000000u,0x801},{0x80000000u,1,0x80000000u,0},
        {0x80000000u,UINT32_MAX,0x80000000u,0x801},
    };
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++) {
        uint32_t flags=0xad7;
        assert(di_desktop_bits(cases[i][0],cases[i][1],&flags)==cases[i][2]);
        assert(flags==((0xad7&~0x801u)|cases[i][3]));
    }
    for (unsigned trial=0;trial<1024;trial++) {
        unsigned char visited[0x6000/2]={0};
        uint32_t base=trial==1023?0xffffe100u:0x100000+2*trial;
        uint32_t dest=base;
        unsigned written=0;
        for (unsigned row=0;row<48;row++) {
            uint32_t line=base+(row%4)*6144+(row/4)*512;
            assert(dest==line);
            for (unsigned column=0;column<=64;column++) {
                uint32_t p=(line+2*column-base)/2;
                assert(p<sizeof visited && !visited[p]);
                visited[p]=1;
                ++written;
            }
            dest=drv_advance(dest+128,(row+1)%4);
        }
        assert(dest==base+0x1800 && written==3120);
    }
    assert(DRV_BANK_WORDS==3072 && DRV_BANK_START==0x1ba000 && DRV_BANK_TAIL==32);
    puts("1024 bank layouts, 65536 byte replacements, 65542 signed desktop products");
    return 0;
}
