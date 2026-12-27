/* The menu atlas stores one-based indices. Records keep their dimensions
   in the game arena so the panel and button layout code can read them. */
#include "bitmap.h"
#include "native_bitmapio.h"
#include "platform/display.h"
#include "platform/game_memory.h"
#include "platform/game_files.h"
#include "platform/rewrite_display_layout.h"
#include "platform/rewrite_startupsvc.h"
#include "ui/rewrite_configsvc.h"
#include "platform/records.h"
#include <string.h>

static uint32_t read_image(FILE *file) {
    FcBitmapHeader header;
    if (!fc_bitmap_header(file,&header)) return 0;
    uint32_t size=fc_surface_size(header.width,header.height);
    uint32_t pixels=fc_game_allocate(size);
    if (!pixels) return 0;
    FcSurface surface={fc_game_pointer(pixels),header.width,header.height,
                       fc_surface_pitch(header.width)};
    memset(surface.pixels,0,size);
    uint32_t image=0;
    if (fc_bitmap_decode(file,&header,&surface,fc_get_u8(PC_DISPLAY_RGB565)))
        image=fc_game_allocate(BIO_RECORD_SIZE);
    if (!image) {
        fc_game_release(pixels);
        return 0;
    }
    memset(fc_game_pointer(image),0,BIO_RECORD_SIZE);
    fc_set_u32(image+BIO_SURFACE,pixels);
    fc_set_u32(image+BIO_WIDTH,surface.width);
    fc_set_u32(image+BIO_HEIGHT,surface.height);
    fc_set_u32(image+BIO_PITCH,surface.pitch);
    fc_set_u32(image+BIO_BPP,16);
    return image;
}

uint32_t fc_bitmap_load(uint32_t path) {
    const char *name=fc_game_pointer(path);
    if (!fc_get_u8(PC_DISPLAY_ACTIVE) || !bio_bitmap_path(name)) return 0;
    FILE *file=fc_game_open(name);
    if (!file) return 0;
    uint32_t image=read_image(file);
    fc_game_close(file);
    return image;
}

void fc_bitmap_release(uint32_t image) {
    if (!image) return;
    fc_game_release(fc_get_u32(image+BIO_SURFACE));
    fc_game_release(image);
}

void fc_bitmap_free_list(uint32_t list) {
    if (!list) return;
    uint32_t count=fc_get_u32(list),table=fc_get_u32(list+4);
    for (uint32_t i=0;i<count;i++) fc_bitmap_release(fc_get_u32(table+4*i));
    fc_game_release(table);
    fc_game_release(list);
}

static uint32_t read_list(FILE *file) {
    uint32_t count;
    if (fread(&count,4,1,file)!=1 || count>UINT32_MAX/4) return 0;
    uint32_t list=fc_game_allocate(8);
    if (!list) return 0;
    uint32_t table=fc_game_allocate(4*count);
    if (!table && count) {
        fc_game_release(list);
        return 0;
    }
    fc_set_u32(list+4,table);
    for (uint32_t i=0;i<count;i++) {
        uint32_t image=read_image(file);
        if (!image) {
            fc_set_u32(list,i);
            fc_bitmap_free_list(list);
            return 0;
        }
        fc_set_u32(table+4*i,image);
    }
    fc_set_u32(list,count);
    return list;
}

uint32_t fc_bitmap_load_list(uint32_t name) {
    uint32_t path=fc_config_data_path(FC_PATH_GAME,name);
    if (!fc_get_u8(PC_DISPLAY_ACTIVE)) return 0;
    FILE *file=fc_game_open(fc_game_pointer(path));
    if (!file) return 0;
    uint32_t list=read_list(file);
    fc_game_close(file);
    return list;
}

uint32_t fc_bitmap_at(uint32_t list,uint32_t index) {
    if (!fc_get_u8(PC_DISPLAY_ACTIVE) || !list || !index) return 0;
    if (index>fc_get_u32(list)) {
        fprintf(stderr,"[MessageBox] %s: %s\n",(const char *)fc_game_pointer(PC_ATLAS_ERROR_TITLE),
                (const char *)fc_game_pointer(PC_ATLAS_ERROR_TEXT));
        fc_game_exit(UINT32_MAX);
        return 0;
    }
    return fc_get_u32(fc_get_u32(list+4)+4*(index-1));
}

int fc_bitmap_surface(uint32_t image,FcSurface *surface) {
    if (!image || fc_get_u32(image+BIO_BPP)!=16) return 0;
    uint32_t pixels=fc_get_u32(image+BIO_SURFACE);
    if (!pixels) return 0;
    *surface=(FcSurface){fc_game_pointer(pixels),(int32_t)fc_get_u32(image+BIO_WIDTH),
                         (int32_t)fc_get_u32(image+BIO_HEIGHT),(int32_t)fc_get_u32(image+BIO_PITCH)};
    return 1;
}

int fc_bitmap_draw(uint32_t image,int32_t x,int32_t y,int32_t columns) {
    FcSurface surface;
    if (!fc_bitmap_surface(image,&surface)) return 0;
    return fc_display_blit(&surface,x,y,columns?columns:surface.width);
}
