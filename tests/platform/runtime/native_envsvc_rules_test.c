/* Standalone rules. No guest memory, emulator or generated module. */
#include "platform/runtime/native_envsvc.h"
#include <stdio.h>
#include <stdlib.h>

static void check(int ok,const char *label,uint32_t index) {
    if (!ok) {
        fprintf(stderr,"%s at input %u\n",label,index);
        exit(1);
    }
}
int main(void) {
    unsigned cases=0;
    for (unsigned byte=0;byte<256;++byte) {
        check(env_separator(byte)==(byte==' ' || byte=='\t'),"separator",byte);
        for (unsigned mask=0;mask<256;++mask) {
            uint32_t word=(byte<<8)|mask;
            check(env_byte_class(byte|0x100,0x10000,mask|0x100,0x10000)==!!(byte&mask),
                  "narrow mask",word);
            check(env_byte_class(0,word,~0u,0xa048)==!!(word&0xa048),"wide mask",word);
            cases+=2;
        }
    }
    for (unsigned i=0;i<65536;i++) {
        uint32_t count=i<32768?i:UINT32_MAX-(i-32768);
        for (unsigned state=0;state<4;state++) {
            EnvQuote q=env_quoted_slashes(count,(state>>1)&1,state&1);
            check(q.slashes*2u+(count%2u)==count,"slash pairs",count);
            check(q.toggle==(count%2u==0),"quote switch",count);
            check(q.copy==((count%2u)!=0 || state==3),"quote output",count);
            check(q.skip==(state==3 && (count%2u)==0),"quote pair",count);
            cases++;
        }
    }
    const uint32_t expected[]={1041,2052,1042,1028,0,0};
    for (unsigned i=0;i<6;i++) check(env_locale_result(i)==expected[i],"locale",i);
    printf("%u scalar cases\n",cases);
    return 0;
}
