/* Reference words are produced by the independent rational model. */
#include "rendering/software/native_rasterdispatch.h"
#include <stdio.h>
#include "rendering/software/rewrite_rasterdispatch.h"
#include <assert.h>

static void menu_clocks(void) {
    for (unsigned phase=0;phase<=2;phase+=2) {
        uint32_t stamp=phase?0:0xfffffff0;
        uint32_t row[68]={[0]=68,[2]=0x45b1c0,[3]=0x40bd00,[4]=1,[5]=phase,
                          [6]=7,[7]=9,[8]=108,[34]=0x61000005,[35]=stamp,
                          [64]=0x69000002,[65]=stamp};
        FcRasterClock source={1,phase,7,9,56,stamp,1};
        static const unsigned words[]={0,4,5,6,7,8,21,34,35,64,65};
        for (unsigned i=0;i<sizeof words/sizeof *words;i++) {
            uint32_t copy[68];
            memcpy(copy,row,sizeof row);
            copy[words[i]]^=1;
            assert(!fc_raster_menu_record(copy,&source));
            assert(source.pending==1);
        }
        uint32_t copy[68];
        memcpy(copy,row,sizeof row);
        copy[3]=0x411500;
        assert(fc_raster_menu_record(copy,&source));
        assert(source.pending==1 && copy[35]==stamp && copy[65]==stamp);
        assert(fc_raster_menu_record(row,&source));
        assert(!source.pending && row[35]==0x40be5d && row[65]==0x40be5d);
        assert(!fc_raster_menu_record(row,&source));
    }
}

int main(void) {
    menu_clocks();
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
