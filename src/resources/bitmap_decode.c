/* Files in a menu atlas are concatenated complete PC bitmaps. Consume
   the final padding and any trailer before reading the next member. */
#include "bitmap.h"
#include "native_bitmapio.h"
#include <stdlib.h>

static uint32_t word(const uint8_t *p) {
    uint32_t n;
    memcpy(&n,p,sizeof n);
    return n;
}

int fc_bitmap_header(FILE *file,FcBitmapHeader *header) {
    uint8_t file_header[BIO_FILE_HEADER],info[BIO_INFO_HEADER];
    if (!bio_member_headers(file,file_header,info)) return 0;
    *header=(FcBitmapHeader){
        (int32_t)word(info+4),(int32_t)word(info+8),word(info+14)&65535u,
        word(file_header+2),word(info+16)
    };
    return fc_surface_size(header->width,header->height)!=0;
}

static void convert_row(uint8_t *to,const uint8_t *from,int32_t count,int rgb565,int bgr) {
    for (int32_t i=0;i<count;i++) {
        uint16_t pixel;
        if (bgr) {
            pixel=(uint16_t)bio_bgr(from[0],from[1],from[2],rgb565);
            from+=3;
        } else {
            memcpy(&pixel,from,2);
            pixel=(uint16_t)bio_promote(pixel);
            from+=2;
        }
        memcpy(to,&pixel,2);
        to+=2;
    }
}

int fc_bitmap_decode(FILE *file,const FcBitmapHeader *h,FcSurface *dst,int rgb565) {
    if (h->compression || h->width!=dst->width || h->height!=dst->height ||
        !fc_surface_size(h->width,h->height) || dst->pitch<2*h->width) return 0;
    uint32_t bytes=bio_source_bytes(h->width,h->bits),pad=bio_padding(bytes);
    int direct=h->bits==16 && !rgb565;
    int convert=h->bits==24 || (h->bits==16 && rgb565);
    uint8_t *row=convert?malloc(bytes):NULL;
    if (convert && !row) return 0;
    int ok=1;
    for (int32_t y=h->height;y && ok;) {
        uint8_t *to=dst->pixels+(size_t)--y*dst->pitch;
        if (direct) ok=fread(to,1,bytes,file)==bytes;
        else if (convert) {
            ok=fread(row,1,bytes,file)==bytes;
            if (ok) convert_row(to,row,h->width,rgb565,h->bits==24);
        } else {
            /* The PC reader consumes other depths without drawing them. */
            ok=bio_skip(file,bytes);
        }
        if (ok) ok=bio_skip(file,pad);
    }
    free(row);
    return ok && bio_skip(file,bio_trailing(h->size,BIO_ORIGIN,bytes,pad,h->height));
}
