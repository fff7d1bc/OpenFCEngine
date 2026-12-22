/* Integer rules are independent of the guest frame, OS and page directory. */
#include "platform/runtime/native_heapsvc.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static void check(uint32_t actual,uint32_t expected,uint32_t sample,const char *label) {
    if (actual==expected) return;
    fprintf(stderr,"%s sample %u expected %08x got %08x\n",label,sample,expected,actual);
    exit(1);
}
static uint32_t rounded(uint32_t n) {
    return (uint32_t)((((uint64_t)n+15)/16)*16);
}
int main(void) {
    uint32_t state=0x5c31ae21u;
    for (uint32_t i=0;i<65536;i++) {
        state=state*1664525u+1013904223u;
        uint32_t n=(i<1024?i:i>64511?(UINT32_MAX-i+64512):state);
        uint32_t count=i&1?1u:(i&2?65536u:state^0x178b2u);
        uint32_t product=(uint32_t)((uint64_t)count*n);
        uint32_t zeroed=product;
        if (product<=UINT32_MAX-31) zeroed=product?rounded(product):16;
        uint32_t cutoff=i%3==0?n:480;
        uint32_t units=i%241;
        uint32_t available=16*units;
        uint32_t requested=(i&1)?n:i%3841;
        uint32_t cursor=i*0x81d0a11u;
        check(heap_round_bytes(n),rounded(n),i,"rounding");
        check(heap_array_bytes(count,n),zeroed,i,"array request");
        check(heap_use_small(n,cutoff,0),n<=cutoff,i,"allocation cutoff");
        check(heap_use_small(n,cutoff,1),n<cutoff,i,"resize cutoff");
        check(heap_copy_bytes(units,requested),available<requested?available:requested,i,"move extent");
        check(exit_offset(state,cursor),((cursor-state)/4)*4,i,"exit cursor");
    }
    puts("393216 scalar cases");
    return 0;
}
