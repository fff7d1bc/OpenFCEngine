/* Independent representation of a guest draw command. The real engine
   reads partial fields and cannot alias a live buffer through this type. */
#include <assert.h>
#include <stddef.h>
#include "rendering/rewrite_draw_layout.h"
#include "rendering/software/rewrite_raster_layout.h"

typedef struct {
    uint32_t first;
    uint8_t command,format,blend,slot;
    uint8_t uv[4][2];
    uint32_t palette,pixels;
    uint8_t colour[4][4];
    int16_t xy[4][2];
} FixturePacket;

typedef struct {
    int32_t x,y;
    uint32_t untouched[2];
    uint16_t level,r,g,b;
    float u,v;
} RasterVertex;

typedef struct { uint32_t rows,x; float dx; } RightEdge;
typedef struct { uint32_t u,v,level,r,g,b; } Channels;
typedef struct { RightEdge edge; Channels step,start; } LeftEdge;

static void check_raster_layout(void) {
    assert(FC_RASTER_PIXELS==0x48cca4 && FC_RASTER_PALETTE==0x48cca8);
    assert(FC_RASTER_VERTICES==0x511d40 && sizeof(RasterVertex)==FC_RASTER_VERTEX_BYTES);
    assert(offsetof(RasterVertex,x)==FC_RASTER_X && offsetof(RasterVertex,y)==FC_RASTER_Y);
    assert(offsetof(RasterVertex,u)==FC_RASTER_U && offsetof(RasterVertex,v)==FC_RASTER_V);
    assert(offsetof(RasterVertex,level)==FC_RASTER_LEVEL);
    assert(offsetof(RasterVertex,r)==FC_RASTER_RED);
    assert(offsetof(RasterVertex,g)==FC_RASTER_GREEN);
    assert(offsetof(RasterVertex,b)==FC_RASTER_BLUE);
    assert(sizeof(RightEdge)==FC_RIGHT_BYTES && sizeof(LeftEdge)==FC_LEFT_BYTES);
    assert(offsetof(RightEdge,x)==FC_EDGE_X && offsetof(RightEdge,dx)==FC_EDGE_DX);
    assert(offsetof(LeftEdge,step.u)==FC_EDGE_DU && offsetof(LeftEdge,start.u)==FC_EDGE_U);
    assert(offsetof(LeftEdge,step.v)==FC_EDGE_DV && offsetof(LeftEdge,start.v)==FC_EDGE_V);
    assert(offsetof(LeftEdge,step.level)==FC_EDGE_DLEVEL && offsetof(LeftEdge,start.level)==FC_EDGE_LEVEL);
    assert(offsetof(LeftEdge,step.r)==FC_EDGE_DRED && offsetof(LeftEdge,start.r)==FC_EDGE_RED);
    assert(offsetof(LeftEdge,step.g)==FC_EDGE_DGREEN && offsetof(LeftEdge,start.g)==FC_EDGE_GREEN);
    assert(offsetof(LeftEdge,step.b)==FC_EDGE_DBLUE && offsetof(LeftEdge,start.b)==FC_EDGE_BLUE);
}

int main(void) {
    check_raster_layout();
    assert(FC_DRAW_RECORDS==0x499b0c && FC_DRAW_CURSOR==0x511dc0);
    assert(FC_DRAW_PACKET_BYTES==56 && sizeof(FixturePacket)==FC_DRAW_PACKET_BYTES);
    assert(offsetof(FixturePacket,command)==FC_DRAW_COMMAND);
    assert(offsetof(FixturePacket,format)==FC_DRAW_FORMAT);
    assert(offsetof(FixturePacket,blend)==FC_DRAW_BLEND);
    assert(offsetof(FixturePacket,slot)==FC_DRAW_SLOT);
    assert(offsetof(FixturePacket,uv)==FC_DRAW_UV);
    assert(offsetof(FixturePacket,palette)==FC_DRAW_PALETTE);
    assert(offsetof(FixturePacket,pixels)==FC_DRAW_PIXELS);
    assert(offsetof(FixturePacket,colour)==FC_DRAW_COLOUR);
    assert(offsetof(FixturePacket,xy)==FC_DRAW_XY);
    for (unsigned i=0;i<32;i++)
        assert(fc_draw_sheet_slot(i)==0x50dc20u+4*i);
    assert(fc_draw_sheet_slot(UINT32_MAX)==0x50dc1c);
    assert(fc_draw_sheet_slot(0x40000000)==0x50dc20);
    const uint32_t bases[]={0,7,0x5102d0,0x7fffffffu,0xfffffff0u,UINT32_MAX};
    for (unsigned i=0;i<sizeof bases/sizeof *bases;i++) {
        uint32_t p=bases[i];
        for (unsigned j=0;j<4;j++) {
            assert(fc_draw_uv(p,j)==p+8+2*j);
            assert(fc_draw_colour(p,j)==p+24+4*j);
            assert(fc_draw_x(p,j)==p+40+4*j);
            assert(fc_draw_y(p,j)==p+42+4*j);
        }
        assert(fc_draw_y(p,3)+2==p+FC_DRAW_PACKET_BYTES);
    }
    return 0;
}
