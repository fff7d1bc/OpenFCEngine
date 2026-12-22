/* Independent scalar checks. The injected mask and dirty saved high
   word matter even when the low 16-bit guest control is unchanged. */
#include "platform/runtime/native_mathinit.h"
#include <stdio.h>
#include <string.h>

static int bits_equal(double x,double y) { return !memcmp(&x,&y,sizeof x); }
int main(void) {
    static const double spacing[]={0.5,0x1p-30,0x1p-30,0x1p-41};
    for (unsigned cw=0;cw<65536;cw++) {
        unsigned mode=(cw>>10)&3;
        double step=spacing[(cw>>8)&3];
        double expected=mode==0?0.:mode==2?-step:step;
        if (!bits_equal(expected,mathinit_division_residue(cw))) return 1;
        uint32_t word=(cw<<16)|(cw^0x5678u);
        uint32_t old=0x75ed0000u|cw;
        uint32_t mask=(cw*0x1234567u)^0xeadc6436u;
        uint32_t merged=mathinit_control(old,word,mask);
        if (((merged^old)&~mask) || ((merged^word)&mask)) return 2;
    }
    for (int i=-32768;i<32768;i++) {
        double value=i*.25;
        double answer[]={nearbyint(value),floor(value),ceil(value),trunc(value)};
        for (unsigned m=0;m<4;m++)
            if (!bits_equal(answer[m],mathinit_integral(value,m<<10))) return 3;
    }
    const double edges[]={-0.,0.,0x1p-1074,-0x1p-1074,0x1.fffffffffffffp51,
                          -0x1.fffffffffffffp51,0x1p52,-0x1p52,0x1.fffffffffffffp1023,
                          -0x1.fffffffffffffp1023};
    for (unsigned i=0;i<sizeof edges/sizeof *edges;i++) {
        double x=edges[i],v[]={nearbyint(x),floor(x),ceil(x),trunc(x)};
        for (unsigned m=0;m<4;m++)
            if (!bits_equal(v[m],mathinit_integral(x,m<<10))) return 4;
    }
    for (unsigned top=0;top<8;top++) {
        uint32_t position=top<<11;
        if (mathinit_compare(-0.,0.,top)!=(position|0x4000u) ||
            mathinit_compare(-1.,0.,top)!=(position|0x0100u) ||
            mathinit_compare(1.,0.,top)!=position ||
            mathinit_compare(NAN,0.,top)!=(position|0x4500u)) return 5;
    }
    puts("65536 control merges, 65536 probe residues, 262184 signed rounds, 32 status words");
    return 0;
}
