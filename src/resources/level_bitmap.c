/* Materialize each mission bitmap as a 64-byte record, a 256 by 256
   indexed surface and 64 prelit palettes for the software renderer. */
#include "platform/rewrite_display_layout.h"
#include "game_stream.h"
#include "game_pool.h"
#include "native_streamsvc.h"
#include "platform/records.h"
#include "rendering/rewrite_draw_layout.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/texture_source.h"
#endif
#include <string.h>

typedef struct {
    uint32_t descriptor,pixels,palette,lookup;
    unsigned depth;
} Bitmap;

static Bitmap directory(uint32_t base,uint32_t bytes) {
    Bitmap bitmap={0};
    for (uint32_t offset=0;offset<bytes;) {
        if (bytes-offset<8) break;
        uint32_t block=base+offset,content=block+8;
        uint32_t length=fc_get_u32(block+4);
        if (length<8 || length>bytes-offset) break;
        switch (fc_get_u32(block)) {
        case 0x43434220: bitmap.descriptor=content+4; break; /* CCB */
        case 0x4c6b5570: bitmap.lookup=content; break; /* LkUp */
        case 0x50444154: bitmap.depth=8; bitmap.pixels=content; break; /* PDAT */
        case 0x50495834: bitmap.depth=4; bitmap.pixels=content; break; /* PIX4 */
        case 0x50583136: bitmap.depth=16; bitmap.pixels=content; break; /* PX16 */
        case 0x504c5554: bitmap.palette=content+4; break; /* PLUT */
        }
        offset+=length;
    }
    return bitmap;
}

static void index_surface(Bitmap source,uint32_t pixels) {
    uint16_t red[256],green[256],blue[256];
    for (unsigned i=0;i<256;i++) {
        uint16_t rgb=fc_get_u16(source.palette+8+i*2);
        red[i]=fc_stream_square(rgb,10);
        green[i]=fc_stream_square(rgb,5);
        blue[i]=fc_stream_square(rgb,0);
    }
    for (unsigned pos=0;pos<65536;pos++) {
        uint16_t colour=fc_get_u16(source.pixels+2*pos);
        if (!colour) {
            fc_set_u8(pixels+pos,0);
            continue;
        }
        uint32_t range=source.lookup+fc_stream_range(colour);
        unsigned first=fc_get_u8(range),last=fc_get_u8(range+256);
        unsigned r=fc_stream_square(colour,10),g=fc_stream_square(colour,5);
        unsigned b=fc_stream_square(colour,0);
        unsigned best=255,minimum=UINT32_MAX;
        /* Keep the first equal candidate. An empty range emits 255. */
        for (unsigned i=first;i<=last;i++) {
            unsigned distance=fc_stream_distance(r,red[i]);
            if (distance>=minimum) continue;
            distance+=fc_stream_distance(g,green[i]);
            if (distance>=minimum) continue;
            distance+=fc_stream_distance(b,blue[i]);
            if (distance<minimum) {
                best=i;
                minimum=distance;
                if (!distance) break;
            }
        }
        fc_set_u8(pixels+pos,best);
    }
}

#ifdef FC_DESKTOP_PLAYER
static const uint8_t *bitmap_read(uint32_t address,size_t bytes) {
    return fc_game_readable(address,bytes)?fc_game_pointer(address):NULL;
}
#endif

void fc_register_bitmap(uint32_t resource) {
    uint32_t asset=fc_get_u32(resource),size=fc_get_u32(resource+32),slot=fc_get_u32(resource+28)-1;
#ifdef FC_DESKTOP_PLAYER
    fc_texture_forget(slot);
#endif
    uint32_t bank=fc_pool_alloc(0x18040,2);
    fc_set_u32(fc_draw_sheet_slot(slot),bank);
    Bitmap source=directory(asset,size);
    if (!source.descriptor || !source.pixels || !source.palette) {
        fc_pool_free(resource);
        return;
    }
    fc_set_u32(source.descriptor+40,source.pixels);
    fc_set_u32(source.descriptor+44,source.palette);
    memcpy(fc_game_pointer(bank),fc_game_pointer(source.descriptor),64);
    uint32_t pixels=bank+64,palettes=pixels+65536;
    fc_set_u32(bank+40,pixels);
    fc_set_u16(bank+36,slot);
    fc_set_u32(bank+48,palettes);
    if (source.depth==16) index_surface(source,pixels);
    else memcpy(fc_game_pointer(pixels),fc_game_pointer(source.pixels),65536);
    fc_set_u32(bank+44,palettes+32*512);
    int use565=fc_get_u8(PC_DISPLAY_RGB565)!=0;
    for (unsigned level=0;level<64;level++) {
        for (unsigned i=0;i<256;i++) {
            unsigned c=fc_get_u16(source.palette+8+i*2);
            unsigned r=fc_stream_lit((c>>10)&31,level);
            unsigned g=fc_stream_lit((c>>5)&31,level);
            unsigned b=fc_stream_lit(c&31,level);
            unsigned high=(r<<5)|g;
            unsigned packed=use565 ? (high<<6)|((c&0x8000)>>10) : (high<<5)|(c&0x8000);
            fc_set_u16(palettes+level*512+i*2,packed|b);
        }
    }
#ifdef FC_DESKTOP_PLAYER
    if (source.depth==16 && use565)
        fc_texture_capture(slot,bank,asset,size,source.descriptor,bitmap_read);
#endif
    fc_pool_free(resource);
}
