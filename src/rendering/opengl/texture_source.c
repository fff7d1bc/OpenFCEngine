/* Keep the original PC colours while the mission bitmap still exists.
   The installed software indices remain authoritative for coverage. */
#include "texture_source.h"
#include "resources/native_streamsvc.h"
#include <string.h>

/* Terrain owns slots 0 through 10. The next word is the shared mesh. */
enum {
    SHEETS=FC_TEXTURE_SHEETS, HEADER=64, PIXELS=256*256, ROW_BYTES=256*2,
    PALETTE_BYTES=64*ROW_BYTES, BANK_BYTES=HEADER+PIXELS+PALETTE_BYTES
};
typedef struct {
    uint64_t serial;
    uint32_t pixels;
    uint16_t source[PIXELS];
    uint8_t indices[PIXELS],palette[PALETTE_BYTES];
} Sheet;
static Sheet sheets[SHEETS];
static uint64_t next_serial;
static int enabled=1;

void fc_texture_reset(void) {
    /* A new mission can reuse both the address and the indexed image. */
    for (unsigned i=0;i<SHEETS;i++) sheets[i].serial=0;
}

void fc_texture_enable(int use_hd) {
    enabled=!!use_hd;
    if (!enabled) fc_texture_reset();
}

void fc_texture_pages(fc_texture_page pages[SHEETS]) {
    for (unsigned i=0;i<SHEETS;i++) {
        const Sheet *s=&sheets[i];
        pages[i]=s->serial ? (fc_texture_page){
            s->serial,s->source,s->indices,s->palette+32*ROW_BYTES
        } : (fc_texture_page){0};
    }
}

void fc_texture_forget(unsigned slot) {
    if (slot<SHEETS) sheets[slot].serial=0;
}

static uint16_t half(const uint8_t *p) {
    return (uint16_t)(p[0]|(unsigned)p[1]<<8);
}
static uint32_t word(const uint8_t *p) {
    return half(p)|((uint32_t)half(p+2)<<16);
}

/* The loader fixes up the selected CCB's pixel and palette addresses.
   Match whole bounded chunks, including the last image format chosen by
   findbitmap. A short or unfamiliar asset stays on the indexed path. */
static const uint8_t *original(const uint8_t *data,uint32_t asset,uint32_t size,
                               uint32_t descriptor,const uint8_t *palette) {
    uint32_t ccb=0,pixels=0,plut=0;
    for (uint32_t at=0;at<size;) {
        if (size-at<8) return NULL;
        uint32_t bytes=word(data+at+4);
        if (bytes<8 || bytes>size-at) return NULL;
        switch (word(data+at)) {
        case 0x43434220: ccb=bytes>=12+HEADER?at+12:0; break; /* CCB */
        case 0x50444154: /* PDAT */
        case 0x50495834: pixels=0; break; /* PIX4 */
        case 0x50583136: pixels=bytes==8+2*PIXELS?at+8:0; break; /* PX16 */
        case 0x504c5554: plut=bytes>=20+ROW_BYTES?at+20:0; break; /* PLUT */
        }
        at+=bytes;
    }
    if (!ccb || !pixels || !plut || descriptor!=asset+ccb ||
        word(data+ccb+40)!=asset+pixels || word(data+ccb+44)!=asset+plut-8) return NULL;

    /* Verify the 565 lighting convention once at upload. Bit 15 of each
       palette word occupies the low green bit in all 64 light rows. */
    for (unsigned i=0;i<256;i++) {
        unsigned colour=half(data+plut+2*i);
        for (unsigned level=0;level<64;level++) {
            unsigned r=fc_stream_lit((colour>>10)&31,level);
            unsigned g=fc_stream_lit((colour>>5)&31,level);
            unsigned b=fc_stream_lit(colour&31,level);
            unsigned expected=(r<<11)|(g<<6)|((colour&0x8000)>>10)|b;
            if (half(palette+level*ROW_BYTES+2*i)!=expected) return NULL;
        }
    }
    return data+pixels;
}

void fc_texture_capture(unsigned slot,uint32_t bank,uint32_t asset,uint32_t size,
                        uint32_t descriptor,FcTextureRead read) {
    if (!enabled || slot>=SHEETS) return;
    Sheet *s=&sheets[slot];
    s->serial=0;
    if (!read || size<2*PIXELS || size>1024*1024 ||
        bank<0x10000000 || bank>0x7effffffu-BANK_BYTES ||
        asset<0x10000000 || asset>0x7effffffu-size ||
        (asset<bank+BANK_BYTES && bank<asset+size)) return;
    const uint8_t *image=read(bank,BANK_BYTES);
    if (!image || half(image+36)!=slot || (image[38]&15)!=7 ||
        word(image+40)!=bank+HEADER || word(image+44)!=bank+HEADER+PIXELS+32*ROW_BYTES ||
        word(image+48)!=bank+HEADER+PIXELS) return;
    const uint8_t *data=read(asset,size);
    if (!data) return;
    const uint8_t *palette=image+HEADER+PIXELS;
    const uint8_t *source=original(data,asset,size,descriptor,palette);
    if (!source) return;

    s->pixels=bank+HEADER;
    for (unsigned i=0;i<PIXELS;i++) s->source[i]=half(source+2*i);
    memcpy(s->indices,image+HEADER,PIXELS);
    memcpy(s->palette,palette,PALETTE_BYTES);
    if (!++next_serial) ++next_serial;
    s->serial=next_serial;
}

uint64_t fc_texture_original(unsigned slot,uint32_t guest_pixels,const uint8_t *indices,
                             const uint8_t *palette,uint64_t known,uint16_t *out) {
    if (slot>=SHEETS || !indices || !palette) return 0;
    const Sheet *s=&sheets[slot];
    if (!s->serial || guest_pixels!=s->pixels ||
        memcmp(indices,s->indices,PIXELS) || memcmp(palette,s->palette,PALETTE_BYTES)) return 0;
    if (s->serial!=known && out) memcpy(out,s->source,sizeof s->source);
    return s->serial;
}
