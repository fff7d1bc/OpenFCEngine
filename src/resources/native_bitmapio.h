#ifndef FC_NATIVE_BITMAPIO_H
#define FC_NATIVE_BITMAPIO_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* PC image layout and arithmetic. Offsets and row-size products wrap
   as 32-bit quantities. No dimensions are rounded up before computing
   the source byte count. */
enum {
    BIO_FILE_HEADER=14, BIO_INFO_HEADER=40, BIO_ORIGIN=54,
    BIO_RECORD_SIZE=44,
    BIO_SURFACE=12, BIO_WIDTH=24, BIO_HEIGHT=28, BIO_PITCH=32, BIO_BPP=36
};
/* The first dot wins and the extension test is case sensitive. */
static inline int bio_bitmap_path(const char *path) {
    const char *suffix=strchr(path,'.');
    return suffix && !strcmp(suffix+1,"bmp");
}

/* Bitmap lists concatenate complete files. A PC bitmap must start its
   pixels immediately after the two packed headers, relative to this
   member. Reading them already leaves the stream at that position. */
static inline int bio_member_headers(FILE *file,uint8_t *header,uint8_t *info) {
    if (fread(header,BIO_FILE_HEADER,1,file)!=1 ||
        fread(info,BIO_INFO_HEADER,1,file)!=1) return 0;
    return header[10]==BIO_ORIGIN && !header[11] && !header[12] && !header[13];
}

/* Consume padding and trailers even on non-seekable input. A seek alone
   cannot detect a truncated last member. */
static inline int bio_skip(FILE *file,uint32_t amount) {
    unsigned char trash[1024];
    while (amount) {
        size_t n=amount<sizeof trash?amount:sizeof trash;
        if (fread(trash,1,n,file)!=n) return 0;
        amount-=(uint32_t)n;
    }
    return 1;
}
static inline uint32_t bio_source_bytes(uint32_t width,uint32_t bits) {
    return width*((uint16_t)bits/8u);
}
static inline uint32_t bio_padding(uint32_t bytes) {
    /* Negative signed remainders produce a pad of five to seven bytes. */
    int32_t remainder=(int32_t)bytes%4;
    return remainder ? (uint32_t)(4-remainder) : 0u;
}
static inline uint32_t bio_trailing(uint32_t total,uint32_t offset,uint32_t row,
                                    uint32_t pad,uint32_t lines) {
    return total-offset-(row+pad)*lines;
}
static inline uint32_t bio_bgr(uint32_t b,uint32_t g,uint32_t r,int format565) {
    /* The extra green bit only comes from 24-bit input. */
    uint32_t rg=format565 ? ((r&248u)<<8)|((g&252u)<<3)
                          : ((r&248u)<<7)|((g&248u)<<2);
    return rg|((b&248u)>>3);
}
static inline uint32_t bio_promote(uint32_t pixel) {
    return ((pixel&0x7fe0u)<<1)|(pixel&31u);
}
#endif
