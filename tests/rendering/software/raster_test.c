/* Synthetic RGB565 surfaces, palette banks and packet fans. All textures
   and palettes are generated here. The row guards expose pitch errors. */
#include "rendering/software/raster.h"
#include <assert.h>
#include <string.h>

enum { WIDTH=6,HEIGHT=4,PITCH=16,GUARD=8 };
static uint8_t surface[PITCH*HEIGHT+2*GUARD];
static uint8_t pixels[65536],palette[131072],multiply[4096];
static const FcRasterTarget target={surface+GUARD,PITCH,WIDTH,HEIGHT,pixels,palette,multiply,0};

static void set(uint8_t *p,uint16_t value) {
    p[0]=(uint8_t)value;
    p[1]=(uint8_t)(value>>8);
}

static uint16_t at(unsigned x,unsigned y) {
    const uint8_t *p=target.pixels+y*PITCH+2*x;
    return (uint16_t)(p[0]|(p[1]<<8));
}

static void clear(uint16_t color) {
    memset(surface,0xa5,sizeof surface);
    for (unsigned y=0;y<HEIGHT;y++)
        for (unsigned x=0;x<WIDTH;x++)
            set(target.pixels+y*PITCH+2*x,color);
}

static void guards(void) {
    for (unsigned i=0;i<GUARD;i++) {
        assert(surface[i]==0xa5);
        assert(surface[sizeof surface-1-i]==0xa5);
    }
    for (unsigned y=0;y<HEIGHT;y++)
        for (unsigned x=2*WIDTH;x<PITCH;x++) assert(target.pixels[y*PITCH+x]==0xa5);
}

static void materials(void) {
    static const FcRasterVertex quad[]={
        {0,0,4,8,12,16,0,0},{0,HEIGHT,4,8,12,16,0,0},
        {WIDTH,HEIGHT,4,8,12,16,0,0},{WIDTH,0,4,8,12,16,0,0}
    };
    /* Each face spans two triangles with the same level. Level 4 selects
       bank 1, whose marker differs from bank 0. */
    static const uint16_t colors[]={
        0x634e,0x41c6,0x39e9,0x4229,0x8c53,
        0x18c1,0x5b0e,0x4a06,0x6a53,0x6a53,
        0xbcdd,0x0040,0x0001,0x528b,0xffff
    };
    const uint16_t base=0x528a;
    for (unsigned i=0;i<sizeof multiply;i++) multiply[i]=(uint8_t)(((i/32)*(i%32))>>5);
    set(palette+2,0x39e9);
    set(palette+2*(256+1),0x6a53);
    for (unsigned opaque=0;opaque<2;opaque++) {
        pixels[0]=(uint8_t)opaque;
        for (unsigned mode=0;mode<=FC_RASTER_WHITE;mode++) {
            clear(base);
            fc_raster_polygon(&target,mode,quad,4);
            uint16_t expected=(!opaque && mode>=2 && mode<14)?base:colors[mode];
            for (unsigned y=0;y<HEIGHT;y++)
                for (unsigned x=0;x<WIDTH;x++) assert(at(x,y)==expected);
            guards();
        }
    }
}

static void clipping(void) {
    /* Row zero starts one row below the top. On each row the right side
       moves two pixels left. Independent 16.16 sampling starts at X+1. */
    static const FcRasterVertex face[]={
        {-2,-1,0,0,0,0,0,0},{-2,3,0,0,0,0,0,0},{6,-1,0,0,0,0,8*65536.0f,0}
    };
    clear(0);
    for (unsigned i=0;i<16;i++) {
        pixels[i]=(uint8_t)i;
        set(palette+2*i,(uint16_t)(0x100+i));
    }
    fc_raster_polygon(&target,FC_RASTER_TEXTURE,face,3);
    for (int y=0;y<HEIGHT;y++)
        for (int x=0;x<WIDTH;x++) assert(at(x,y)==(x<4-2*y?0x103+x:0));
    guards();
}

int main(void) {
    materials();
    clipping();
    return 0;
}
