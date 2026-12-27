#ifndef FC_SOFTWARE_PACKET_H
#define FC_SOFTWARE_PACKET_H

#include "raster.h"
#include "rendering/rewrite_draw_layout.h"
#include <stddef.h>

enum { FC_LINE_RECIPROCALS=4000 };

/* A linked packet is copied in and out because producers may use unaligned
   storage. A zero command can be an eight-byte bucket, not a full packet. */
typedef struct {
    uint32_t link;
    uint8_t style,format,blend,slot;
    struct { uint8_t u,v; } uv[4];
    uint32_t palette,pixels;
    struct { uint8_t level,red,green,blue; } color[4];
    struct { int16_t x,y; } xy[4];
} FcDrawPacket;

_Static_assert(sizeof(FcDrawPacket)==FC_DRAW_PACKET_BYTES &&
               offsetof(FcDrawPacket,style)==FC_DRAW_COMMAND &&
               offsetof(FcDrawPacket,uv)==FC_DRAW_UV &&
               offsetof(FcDrawPacket,palette)==FC_DRAW_PALETTE &&
               offsetof(FcDrawPacket,pixels)==FC_DRAW_PIXELS &&
               offsetof(FcDrawPacket,color)==FC_DRAW_COLOUR &&
               offsetof(FcDrawPacket,xy)==FC_DRAW_XY,"packet layout");

typedef struct {
    unsigned first,count;
    int32_t top,bottom;
} FcPacketBounds;

int32_t fc_packet_scale(int16_t value,unsigned mode);
int fc_packet_prepare(FcDrawPacket *packet,unsigned mode,int desaturate,
                      int32_t height,FcPacketBounds *bounds);
void fc_packet_primitive(const FcRasterTarget *target,const FcDrawPacket *packet,
                         const FcPacketBounds *bounds,unsigned mode,int wide,
                         const uint32_t *inverse);

#endif
