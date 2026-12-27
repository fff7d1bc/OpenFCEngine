/* Synthetic bitmap members and pixel arithmetic. */
#include "resources/native_bitmapio.h"
#include <stdio.h>
#include <stdlib.h>

static void check(int value,const char *label) {
    if (value) return;
    fprintf(stderr,"%s\n",label);
    exit(1);
}
static void check_members(void) {
    check(bio_bitmap_path("C:\\Missions\\Load.bmp"),"lowercase extension");
    check(!bio_bitmap_path("Load.BMP") && !bio_bitmap_path("Load.old.bmp") &&
          !bio_bitmap_path("Load.bmp1") && !bio_bitmap_path("Load"),"first dot and exact extension");
    FILE *file=tmpfile();
    check(file!=NULL,"temporary bitmap list");
    uint8_t bytes[2137]={0},header[BIO_FILE_HEADER],info[BIO_INFO_HEADER];
    bytes[10]=BIO_ORIGIN;
    bytes[BIO_FILE_HEADER+4]=11;
    check(fwrite(bytes,1,sizeof bytes,file)==sizeof bytes,"first bitmap");
    bytes[BIO_FILE_HEADER+4]=17;
    check(fwrite(bytes,1,BIO_ORIGIN,file)==BIO_ORIGIN,"second bitmap");
    for (unsigned i=10;i<14;i++) {
        ++bytes[i];
        check(fwrite(bytes,1,BIO_ORIGIN,file)==BIO_ORIGIN,"bad offset");
        --bytes[i];
    }
    check(fwrite(bytes,1,BIO_ORIGIN-1,file)==BIO_ORIGIN-1,"truncated member");
    rewind(file);
    check(bio_member_headers(file,header,info) && info[4]==11,"first header");
    check(bio_skip(file,0) && bio_skip(file,sizeof bytes-BIO_ORIGIN),"large trailer");
    check(bio_member_headers(file,header,info) && info[4]==17,"second header");
    for (unsigned i=10;i<14;i++) check(!bio_member_headers(file,header,info),"reject offset");
    check(!bio_member_headers(file,header,info) && feof(file),"short info header");
    rewind(file);
    check(!bio_skip(file,UINT32_MAX) && feof(file),"trailer wraps past end");
    check(!bio_member_headers(file,header,info),"missing file header");
    check(!fclose(file),"close bitmap list");
}
int main(void) {
    check_members();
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
        }
    }
    puts("16777216 BGR, 65536 RGB555, 262144 pitch cases");
    return 0;
}
