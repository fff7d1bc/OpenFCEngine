/* Pure arithmetic tests. No game files or platform APIs required. */
#include "resources/native_bitmapio.h"
#include <stdio.h>
#include <stdlib.h>

static void check(int value,const char *label) {
    if (value) return;
    fprintf(stderr,"%s\n",label);
    exit(1);
}
int main(void) {
    for (uint32_t r=0;r<256;r++) for (uint32_t g=0;g<256;g++) {
        for (uint32_t b=0;b<256;b++) {
            uint32_t rgb555=(r/8)*1024+(g/8)*32+b/8;
            uint32_t rgb565=(r/8)*2048+(g/4)*32+b/8;
            check(bio_bgr(b,g,r,0)==rgb555,"BGR to RGB555");
            check(bio_bgr(b,g,r,1)==rgb565,"BGR to RGB565");
            check(bio_bgr(b,g,r,0x80)==rgb565,"nonzero selection");
        }
    }
    for (uint32_t value=0;value<=65535;value++) {
        uint32_t r=(value/1024)%32,g=(value/32)%32,b=value%32;
        check(bio_promote(value)==r*2048+g*64+b,"RGB555 to RGB565");
        check(bio_surface_caps(value)==(value%256==1?0x840:0x40),"surface selector");
        uint32_t cap=0x1000000;
        if (value%2) cap+=value&256u?0x2000:0x8000;
        check(bio_blt_flags(value%256,value/256)==cap,"Blt color key");
        const uint32_t prefixes[]={0,0x7fff0000,0x80000000,0xffff0000};
        for (unsigned j=0;j<4;j++) {
            uint32_t width=prefixes[j]+value;
            uint32_t bytes=bio_source_bytes(width,0xabc00018u);
            check(bytes==(uint32_t)(3*(uint64_t)width),"wrapped scanline size");
            int64_t signed_bytes=bytes;
            if (bytes>>31) signed_bytes-=INT64_C(4294967296);
            int32_t remainder=(int32_t)(signed_bytes-(signed_bytes/4)*4);
            uint32_t pad=bio_padding(bytes);
            check(pad==(remainder?(unsigned)(4-remainder):0),"scanline alignment");
            uint32_t size=0xdeadbeef;
            uint32_t trailer=bio_trailing(size,54,bytes,pad,23);
            check(trailer+(bytes+pad)*23u+54u==size,"trailer wrapping");
            uint32_t bottom=bio_bottom(size,bytes,width);
            check(bottom-width*bytes==size-bytes,"bottom row wrapping");
        }
    }
    puts("16777216 BGR, 65536 RGB555 and key pairs, 262144 pitch cases");
    return 0;
}
