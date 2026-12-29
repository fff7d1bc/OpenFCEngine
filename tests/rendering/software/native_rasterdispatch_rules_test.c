/* Reference words are produced by the independent rational model. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>

double fc_test_raster_precision(double value,uint16_t control);
uint32_t fc_test_raster_top(int32_t a,int32_t b,int32_t c);

int main(void) {
    assert(fc_test_raster_precision(16777217.,0x7f)==16777216.);
    assert(fc_test_raster_precision(16777217.,0x27f)==16777217.);
    assert(fc_test_raster_precision(16777217.,0x87f)==16777218.);
    assert(fc_test_raster_precision(-16777217.,0x47f)==-16777218.);
    assert(fc_test_raster_precision(-16777219.,0xc7f)==-16777218.);
    uint64_t row[3];
    unsigned count=0;
    while (fread(row,sizeof *row,3,stdin)==3) {
        double input,output;
        memcpy(&input,row,sizeof input);
        for (unsigned kind=0;kind<2;kind++) {
            output=fc_test_raster_precision(input,kind?0xc7f:0x7f);
            if (memcmp(&output,row+1+kind,sizeof output)) {
                fprintf(stderr,"precision sample %u direction %u\n",count,kind);
                return 1;
            }
        }
        if (fc_test_raster_precision(input,0x27f)!=input) return 1;
        count++;
    }
    if (!feof(stdin) || !count) return 2;
    if (fc_test_raster_top(2,2,2)!=0 || fc_test_raster_top(3,2,2)!=1 ||
        fc_test_raster_top(4,5,-1)!=2 || fc_test_raster_top(2,-1,3)!=1)
        return 1;
    printf("%u arithmetic inputs, nearest, chop and binary64 transport\n",count);
    return 0;
}
