/* Independent scalar oracle for frame arithmetic and all 1555 inputs.
   Build with NDEBUG unset. It does not need game or display access. */
#include "platform/native_displayframe.h"
#include <assert.h>
#include <stdio.h>

static unsigned rounding(unsigned channel,unsigned lower) {
    return channel/2+((channel&1) && channel!=31 && lower);
}
static unsigned convert(unsigned v,unsigned odd,unsigned dither) {
    if (!v) return 0;
    unsigned alpha=v>=32768?8:15;
    unsigned r=rounding((v/1024)%32,odd&&dither);
    unsigned g=rounding((v/32)%32,!odd&&dither);
    unsigned b=rounding(v%32,odd&&dither);
    return 4096*alpha+256*r+16*g+b;
}

int main(void) {
    for (unsigned v=0;v<=65535;v++) {
        unsigned rgb=v%32768;
        assert(df_palette_color(v)==((v<32768?32768:0)+(rgb?rgb:1)));
        for (unsigned phase=0;phase<=1;phase++) {
            assert(df_software_color(v,4,phase)==convert(v,phase,0));
            assert(df_software_color(v,8,phase)==convert(v,phase,1));
            assert(df_software_color(v,16,phase)==convert(v,phase,1));
            assert(df_software_color(v,24,phase)==convert(v,phase,1));
        }
        assert(df_classic_style((v<<16)|0xab21)==(((v&0x7f30)|0xca)<<16|0xab21u));
        int32_t x=(int16_t)v;
        if (x%4) {
            uint32_t aligned=df_align_window((uint32_t)(x-8),(uint32_t)x);
            assert(!(aligned&3) && aligned-(uint32_t)(x-8)<4);
        }
        assert(df_outer_extent(640,v)==(uint32_t)(1279-v));
        assert(df_page(v,0)==(v/4)*524288u+(v%4)*512u);
        assert(df_page(v,1)==v*131072u);
        assert(df_source(7,v,31,65537)==69u+v*65537u);
    }
    for (unsigned b=0;b<256;b++) {
        assert(df_index(4,0,b)==b/16 && df_index(4,1,b)==b%16);
        assert(df_index(8,0,b)==b && df_index(8,1,b)==b);
    }
    assert(df_stride(0)==2048 && df_stride(1)==512);
    puts("65536 colors, placements and pitches, 256 packed indices");
    return 0;
}
