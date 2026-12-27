#include "platform/native_startupsvc.h"
#include <assert.h>
#include <stdio.h>
#include <limits.h>

int main(void) {
    for (unsigned left=0;left<256;left++) {
        for (unsigned right=0;right<256;right++) {
            assert(su_low(0xef003500|right,left)==(0xef003500|left));
            assert(su_archive_retry(left|0x80000000u,right,0)==(!left && right));
        }
    }
    const int64_t choices[]={INT32_MIN,-99,-1,0,1,INT32_MAX};
    for (unsigned i=0;i<6;i++) for (unsigned j=0;j<6;j++)
        assert(su_positive((uint32_t)choices[i],(uint32_t)choices[j])==(choices[i]>choices[j]));
    puts("65536 byte and status pairs and 36 signed renderer pairs");
}
