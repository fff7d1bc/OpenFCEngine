#include "audio/mixer.h"
#include <assert.h>

static int expected(uint32_t input,int pan){
    uint32_t product=(uint32_t)((uint64_t)input*(pan?20000:10000));
    int64_t signed_product=product<(1u<<31)?(int64_t)product:(int64_t)product-4294967296LL;
    int64_t level=(signed_product/127-10000)/6;
    if(level< -10000)return -10000;
    if(level>0 && !pan)return 0;
    return level>10000?10000:(int)level;
}

int main(void){
    for(int pan=0;pan<2;pan++){
        for(unsigned n=0;n<65536;n++){
            uint32_t samples[]={n,0u-n,0x4512092du*n};
            for(unsigned i=0;i<3;i++)
                assert(fc_sample_db(samples[i],pan)==expected(samples[i],pan));
        }
    }
    assert(fc_sample_db(0,0)==-1666);
    assert(fc_sample_db(127,0)==0);
    assert(fc_sample_db(64,1)==13);
    return 0;
}
