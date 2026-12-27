/* Each lane reads its request after the preceding lane publishes.
   Test zero requests, negative rounding, wrapping and partial overlap. */
#include <assert.h>
#include <string.h>
#include "math/native_bank.h"

static uint32_t expected(uint32_t previous,uint32_t request) {
    uint32_t wrapped=(uint32_t)(3ull*previous+request);
    int64_t total=wrapped;
    if (wrapped>INT32_MAX) total-=INT64_C(1)<<32;
    return (uint32_t)(total/4-(total<0 && total%4!=0));
}

int main(void) {
    const uint32_t command[]={6144,3072,-3072};
    uint32_t bank[]={4000,-35,-7000};
    fc_smooth_vector_history(command,bank);
    assert(bank[0]==4536 && bank[1]==741 && bank[2]==0u-6018);
    const uint32_t zero[3]={0};
    fc_smooth_vector_history(zero,bank);
    assert(bank[0]==3402 && bank[1]==555 && bank[2]==0u-4514);

    /* A snapshot of all requests would yield Y=17 and Z=29 here. */
    uint32_t forward[]={4,8,20,32};
    fc_smooth_vector_history(forward,forward+1);
    assert(forward[0]==4 && forward[1]==7 && forward[2]==16 && forward[3]==28);

    const uint32_t values[]={0,1,2,3,4,0xffff,0x10000,INT32_MAX,INT32_MIN,
                              0x80000001u,0xfffffffdu,0xfffffffeu,UINT32_MAX};
    unsigned count=sizeof values/sizeof *values;
    for (unsigned from=0;from<=8;from++) {
        for (unsigned a=0;a<count;a++) for (unsigned b=0;b<count;b++) {
            uint32_t actual[13],want[13];
            for (unsigned i=0;i<13;i++) actual[i]=values[(i+a)%count];
            for (unsigned i=0;i<3;i++) actual[1+from+i]=values[(i+b)%count];
            memcpy(want,actual,sizeof want);
            for (unsigned i=0;i<3;i++) want[5+i]=expected(want[5+i],want[1+from+i]);
            fc_smooth_vector_history(actual+1+from,actual+5);
            assert(memcmp(actual,want,sizeof want)==0);
        }
    }
    return 0;
}
