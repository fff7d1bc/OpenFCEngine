/* Distinguish the CRT recurrence, the returned 15 bits and slot ownership.
   The independent arithmetic path uses shifts and subtraction. */
#include "platform/runtime/native_threadsvc.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    const unsigned owned[]={0x24,0x28,0x30,0x38,0x40,0x44};
    for (unsigned i=0;i<6;i++) if (thread_owned_field(i)!=owned[i]) return 1;
    const uint32_t first[]={41,18467,6334,26500,19169,15724,11478,29358};
    uint32_t seed=1;
    for (unsigned i=0;i<sizeof first/sizeof *first;i++) {
        seed=thread_next_seed(seed);
        if (thread_random_value(seed)!=first[i]) return 2;
    }
    for (uint32_t upper=0;upper<=65535;upper++) {
        const uint32_t lower[]={0,1,2,0x7fff,0x8000,0x8001,0xfffe,0xffff};
        for (unsigned i=0;i<8;i++) {
            uint32_t a=(upper<<16)|lower[i];
            uint32_t term=(a+(a+a*3u)*3u)<<4;
            term=((term+a)<<8)-a;
            uint32_t expected=a+4u*term+0x269ec3u;
            if (thread_next_seed(a)!=expected || thread_random_value(a)!=(upper%32768u)) return 3;
        }
    }
    puts("524288 scalar cases");
    return 0;
}
