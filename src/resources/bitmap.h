#ifndef FC_RESOURCE_BITMAP_H
#define FC_RESOURCE_BITMAP_H

#include "platform/surface.h"
#include <stdio.h>

/* The atlas loader reports a missing button or panel through these
   two strings in the live menu data. */
enum { PC_ATLAS_ERROR_TEXT=0x48af38, PC_ATLAS_ERROR_TITLE=0x48af4c };

typedef struct {
    int32_t width,height;
    uint32_t bits,size,compression;
} FcBitmapHeader;

int fc_bitmap_header(FILE *file,FcBitmapHeader *header);
int fc_bitmap_decode(FILE *file,const FcBitmapHeader *header,FcSurface *dst,int rgb565);

uint32_t fc_bitmap_load(uint32_t path);
uint32_t fc_bitmap_load_list(uint32_t name);
void fc_bitmap_release(uint32_t image);
void fc_bitmap_free_list(uint32_t list);
uint32_t fc_bitmap_at(uint32_t list,uint32_t index);
int fc_bitmap_surface(uint32_t image,FcSurface *surface);
int fc_bitmap_draw(uint32_t image,int32_t x,int32_t y,int32_t columns);

#endif
