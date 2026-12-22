#include "video/native_movieops.h"
#include <stdio.h>
int main(void) {
    for (uint32_t i=0;i<65536;i++) {
        uint32_t v=i*0x4512092du;
        uint32_t flags=(i+1)*0x10203401u;
        uint32_t low=v/256*256;
        if (movieops_low(v,flags)!=low+flags%256) return 1;
        if (movieops_active(v,flags)!=(v?low+flags%2:0)) return 2;
        if (movieops_terminal(i)!=(i>=1 && i<=2)) return 3;
        uint32_t words=movieops_copy_count(v,4),tail=movieops_copy_count(v,1);
        if (tail>=4 || words>v/4 || words*4+tail!=v) return 4;
    }
    puts("65536 packed bytes, movie latches, event codes and copy partitions");
    return 0;
}
