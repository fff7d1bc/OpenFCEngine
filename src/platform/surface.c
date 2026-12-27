#include "surface.h"
#include <stddef.h>
#include <string.h>

enum { MAX_EDGE=8192 };

int32_t fc_surface_pitch(int32_t width) {
    return width>0 && width<=MAX_EDGE?(2*width+3)&~3:0;
}

uint32_t fc_surface_size(int32_t width,int32_t height) {
    if (height<=0 || height>MAX_EDGE) return 0;
    return (uint32_t)(fc_surface_pitch(width)*height);
}

void fc_surface_fill(FcSurface *s,uint16_t color) {
    for (int32_t y=0;y<s->height;y++) {
        uint8_t *row=s->pixels+(size_t)y*s->pitch;
        if (!color) memset(row,0,(size_t)2*s->width);
        else for (int32_t x=0;x<s->width;x++) memcpy(row+2*x,&color,2);
    }
}

/* Clip both ends of a transfer without changing the relationship between
   source and destination pixels. Compute the gaps in a wider signed type. */
static int clip(int32_t *from,int32_t *to,int32_t *length,int32_t input,int32_t output) {
    int64_t lo=0,hi=*length;
    if (*from<0) lo=-(int64_t)*from;
    if ((int64_t)*to+lo<0) lo=-(int64_t)*to;
    if ((int64_t)*from+hi>input) hi=(int64_t)input-*from;
    if ((int64_t)*to+hi>output) hi=(int64_t)output-*to;
    if (hi<=lo) return 0;
    *from=(int32_t)(*from+lo);
    *to=(int32_t)(*to+lo);
    *length=(int32_t)(hi-lo);
    return 1;
}

void fc_surface_copy(FcSurface *dst,int32_t x,int32_t y,const FcSurface *src,FcSurfaceRect area) {
    if (!clip(&area.x,&x,&area.width,src->width,dst->width) ||
        !clip(&area.y,&y,&area.height,src->height,dst->height)) return;
    int backwards=src->pixels==dst->pixels && y>area.y;
    for (int32_t i=0;i<area.height;i++) {
        int32_t dy=backwards?area.height-1-i:i;
        const uint8_t *from=src->pixels+(size_t)(area.y+dy)*src->pitch+2*area.x;
        uint8_t *to=dst->pixels+(size_t)(y+dy)*dst->pitch+2*x;
        memmove(to,from,(size_t)2*area.width);
    }
}
