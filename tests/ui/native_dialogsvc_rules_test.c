#include "ui/native_dialogsvc.h"
#include <assert.h>

static int64_t signed_word(uint32_t word) {
    return (int64_t)word-(word>>31?INT64_C(4294967296):0);
}
int main(void) {
    for (unsigned k=0;k<65536;k++) {
        assert(dialogsvc_low(0xef2416a9u,k)==0xef241600u+(k%256));
        assert((dialogsvc_command(0xf9120000u+k)<4)==(0x471<=k && k<=0x474));
        assert(dialogsvc_half(k)==k/2u);
        assert(dialogsvc_half(0u-k)==0u-k/2u);
    }
    const uint32_t boundaries[]={0,1,2,3,UINT32_MAX,0x80000000u,0x7fffffffu,0x80000001u};
    for (unsigned i=0;i<8;i++) for (unsigned j=0;j<8;j++) for (unsigned k=0;k<8;k++) {
        uint32_t start=boundaries[i],end=boundaries[j],size=boundaries[k];
        int64_t expected=signed_word(end-start)/2-signed_word(size)/2;
        assert(dialogsvc_offset(start,end,size)==(uint32_t)expected);
    }
    return 0;
}
