#ifndef FC_PLATFORM_SURFACE_H
#define FC_PLATFORM_SURFACE_H

#include <stdint.h>

/* RGB565, byte pitch, top row first. The caller owns the pixels. */
typedef struct {
    uint8_t *pixels;
    int32_t width,height,pitch;
} FcSurface;

typedef struct {
    int32_t x,y,width,height;
} FcSurfaceRect;

int32_t fc_surface_pitch(int32_t width);
uint32_t fc_surface_size(int32_t width,int32_t height);
void fc_surface_fill(FcSurface *surface,uint16_t color);
void fc_surface_copy(FcSurface *dst,int32_t x,int32_t y,const FcSurface *src,FcSurfaceRect area);

#endif
