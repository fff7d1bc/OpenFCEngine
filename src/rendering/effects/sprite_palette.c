/* Animated sprite sheets store variable-length UV rows and a 256-entry
   palette per row. The two indexed pages each occupy 64 KiB. */
#include "sprites.h"
#include "native_sprites.h"
#include "rewrite_sprite_layout.h"
#include "platform/records.h"
#include "platform/rewrite_display_layout.h"
#include "resources/game_pool.h"
#include "resources/mission_data.h"
#include "gameplay/missions/native_initsvc.h"

enum {
    PYR_PALETTES=0x4a2c04, PYR_PAGE=0x50e2d8, PYR_PAGE2=0x50e2dc,
    PYR_COLORS=256, PYR_VARIANTS=64, PYR_LIGHT_BYTES=0x8004,
    PYR_NEUTRAL=0x4004, PYR_FRAME_BYTES=8
};

static int publish(uint32_t definitions,uint32_t count,uint32_t palettes) {
    uint32_t table=fc_pool_alloc(4+12*count,2);
    if (!table) return 0;
    fc_set_u32(table,count);
    for (unsigned i=0;i<count;i++) {
        uint32_t row=table+4+12*i,definition=fc_get_u32(definitions+4*i);
        uint8_t frames=fc_get_u8(definition+2);
        fc_set_u8(row,frames);
        fc_set_u8(row+1,fc_first_set(fc_get_u8(definition+3)));
        fc_set_u32(row+4,palettes+i*PYR_LIGHT_BYTES+PYR_NEUTRAL);
        fc_set_u32(row+8,definition+4);
        for (unsigned j=0;j<frames;j++) {
            uint32_t page=definition+10+j*PYR_FRAME_BYTES;
            fc_set_u8(page,fc_get_u8(page)+128);
        }
    }
    fc_set_u32(PC_SPRITE_ANIMATIONS,table);
    return 1;
}

static void lighting(uint32_t src,uint32_t table,uint32_t count) {
    int rgb565=!fc_get_u32(PC_DISPLAY_RENDERER) && fc_get_u8(PC_DISPLAY_RGB565);
    for (unsigned i=0;i<count;i++) {
        fc_set_u32(table,fc_get_u32(src));
        src+=4;
        table+=4;
        for (unsigned level=0;level<PYR_VARIANTS;level++) {
            for (unsigned j=0;j<PYR_COLORS;j++) {
                uint16_t pixel=fc_get_u16(src+2*j);
                fc_set_u16(table,fc_sprite_tint(pixel,level,rgb565));
                table+=2;
            }
        }
        src+=PYR_COLORS*2;
    }
}

static int load(uint32_t resource) {
    uint32_t page=fc_pool_alloc(0x20000,0);
    fc_set_u32(PYR_PAGE,page);
    if (!page) return 0;
    fc_set_u32(PYR_PAGE2,page+0x10000);
    uint32_t src=fc_get_u32(resource),count=fc_get_u32(src+8);
    if ((int32_t)count<1) return 0;
    fc_set_u32(PC_PYR_COUNT,count);
    uint32_t definitions=fc_pool_alloc(4*count,2);
    fc_set_u32(PC_PYR_DEFINITIONS,definitions);
    if (!definitions) return 0;
    src+=12;
    for (unsigned i=0;i<count;i++) {
        unsigned bytes=4+PYR_FRAME_BYTES*fc_get_u8(src+2);
        uint32_t row=fc_pool_alloc(bytes,2);
        fc_set_u32(definitions+4*i,row);
        if (!row) {
            /* The release routine only owns rows initialized so far. */
            fc_set_u32(PC_PYR_COUNT,i);
            return 0;
        }
        memcpy(fc_game_pointer(row),fc_game_pointer(src),bytes);
        src+=bytes;
    }
    uint32_t palettes=fc_pool_alloc(PYR_LIGHT_BYTES*count,2);
    fc_set_u32(PYR_PALETTES,palettes);
    if (!palettes) return 0;
    lighting(src+8,palettes,count);
    src+=16+count*(4+2*PYR_COLORS);
    memcpy(fc_game_pointer(page),fc_game_pointer(src),0x20000);
    return publish(definitions,count,palettes);
}

void fc_load_pyramid(uint32_t resource) {
    if (!load(resource)) fc_release_pyramid();
    fc_pool_free(resource);
}
