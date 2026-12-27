#ifndef FC_SOFTWARE_POLYGON_H
#define FC_SOFTWARE_POLYGON_H

#include "native_drawpacket.h"
#include "raster.h"

/* Color slots remain in packet order when a quad is split. */
typedef struct {
    int16_t x,y;
    uint8_t u,v,level,red,green,blue;
} FcPolygonVertex;

typedef struct {
    /* Opaque four-bit spans can touch column width. Keep rows contiguous
       and allow one trailing RGB565 pixel beyond the last surface row. */
    FcRasterTarget target;
    float uv_scale;
    int32_t width,height,top,bottom;
    unsigned first,count;
    uint8_t style,format,blend,wide;
    FcPolygonVertex vertices[4];
} FcPolygon;

void fc_draw_polygon(const FcPolygon *face);
#endif
