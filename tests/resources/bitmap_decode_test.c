/* Synthetic menu atlas with extra bytes between members and padding
   in both the source and destination rows. */
#include "resources/bitmap.h"
#include <assert.h>
#include <string.h>

static void member(FILE *f,unsigned bits,const uint8_t *rows,size_t count) {
    uint8_t header[54]={'B','M'};
    header[2]=(uint8_t)(54+(bits==24?24:bits==16?16:8)+3);
    header[10]=54;
    header[14]=40;
    header[18]=3;
    header[22]=2;
    header[26]=1;
    header[28]=(uint8_t)bits;
    assert(fwrite(header,sizeof header,1,f)==1);
    assert(fwrite(rows,count,1,f)==1);
}

static void check(FILE *f,unsigned depth,int rgb565,const uint16_t *expected) {
    FcBitmapHeader h;
    uint16_t words[10];
    memset(words,0xcd,sizeof words);
    FcSurface dst={(uint8_t *)words,3,2,10};
    assert(fc_bitmap_header(f,&h));
    assert(h.bits==depth && h.width==3 && h.height==2);
    assert(fc_bitmap_decode(f,&h,&dst,rgb565));
    for (unsigned j=0;j<2;j++) {
        assert(!memcmp(words+5*j,expected+3*j,6));
        assert(words[5*j+3]==0xcdcd && words[5*j+4]==0xcdcd);
    }
}

int main(void) {
    const uint8_t bgr[]={
        255,0,0,   0,4,0,     0,0,0,       1,2,3,
        0,0,255,   0,255,0,   255,255,255, 4,5,6,
        11,12,13
    };
    const uint8_t packed[]={
        31,0, 0,128, 0,0,       1,2,
        0,124,224,3, 255,255,   3,4,
        11,12,13
    };
    FILE *f=tmpfile();
    assert(f);
    for (int i=0;i<2;i++) {
        member(f,24,bgr,sizeof bgr);
        member(f,16,packed,sizeof packed);
    }
    member(f,8,packed,11);
    rewind(f);
    check(f,24,1,(uint16_t[]){0xf800,0x07e0,0xffff,31,32,0});
    check(f,16,1,(uint16_t[]){0xf800,0x07c0,0xffdf,31,0,0});
    check(f,24,0,(uint16_t[]){0x7c00,0x03e0,0x7fff,31,0,0});
    check(f,16,0,(uint16_t[]){0x7c00,0x03e0,0xffff,31,0x8000,0});
    check(f,8,1,(uint16_t[]){0xcdcd,0xcdcd,0xcdcd,0xcdcd,0xcdcd,0xcdcd});
    assert(fgetc(f)==EOF);
    fclose(f);

    for (size_t n=1;n<sizeof bgr;n++) {
        f=tmpfile();
        assert(f);
        member(f,24,bgr,n);
        rewind(f);
        FcBitmapHeader h;
        uint8_t data[16];
        FcSurface dst={data,3,2,8};
        assert(fc_bitmap_header(f,&h));
        h.compression=1;
        assert(!fc_bitmap_decode(f,&h,&dst,1) && ftell(f)==54);
        h.compression=0;
        dst.pitch=5;
        assert(!fc_bitmap_decode(f,&h,&dst,1) && ftell(f)==54);
        dst.pitch=8;
        assert(!fc_bitmap_decode(f,&h,&dst,1) && feof(f));
        fclose(f);
    }
    return 0;
}
