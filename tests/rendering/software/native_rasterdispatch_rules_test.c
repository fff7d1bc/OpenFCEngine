/* Reference words are produced by the independent rational model. */
#include "rendering/software/native_rasterdispatch.h"
#include <stdio.h>
#include <assert.h>

int main(void) {
    uint64_t row[3];
    unsigned count=0;
    while (fread(row,sizeof *row,3,stdin)==3) {
        double input,output;
        memcpy(&input,row,sizeof input);
        for (unsigned kind=0;kind<2;kind++) {
            output=fc_rasterdispatch_precision(input,kind?0xc7f:0x7f);
            if (memcmp(&output,row+1+kind,sizeof output)) {
                fprintf(stderr,"precision sample %u direction %u\n",count,kind);
                return 1;
            }
        }
        if (fc_rasterdispatch_precision(input,0x27f)!=input) return 1;
        count++;
    }
    if (!feof(stdin) || !count) return 2;
    if (fc_rasterdispatch_top(2,2,2)!=0 || fc_rasterdispatch_top(3,2,2)!=1 ||
        fc_rasterdispatch_top(4,5,UINT32_MAX)!=2 || fc_rasterdispatch_top(2,UINT32_MAX,3)!=1)
        return 1;
    printf("%u arithmetic inputs, nearest, chop and binary64 transport\n",count);
    return 0;
}
