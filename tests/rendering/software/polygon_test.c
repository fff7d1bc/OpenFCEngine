/* Packet edges and RGB565 writes, including the extra pixel at
   the end of an opaque four-bit span with a tightly packed pitch. */
#include "rendering/software/polygon.h"
#include <assert.h>

static uint8_t surface[20],palette[32],texture[768];

static void set(uint8_t *p,uint16_t value) {
    p[0]=(uint8_t)value;
    p[1]=(uint8_t)(value>>8);
}

static uint16_t at(unsigned i) {
    return (uint16_t)(surface[2*i]|(surface[2*i+1]<<8));
}

static FcPolygon rectangle(void) {
    for (unsigned i=0;i<10;i++) set(surface+2*i,0x2108);
    return (FcPolygon){
        .target={surface,8,4,2,texture,palette,NULL},
        .width=4,.height=2,.bottom=2,.count=4,.wide=1,.style=0xe0,.format=7,
        .vertices={{0,0,0,0,0,128,128,128},{4,0,4,0,0,128,128,128},
                  {4,2,4,0,0,128,128,128},{0,2,0,0,0,128,128,128}}
    };
}

static void rows(uint16_t a,uint16_t b,uint16_t c,uint16_t d) {
    for (unsigned i=0;i<8;i+=4) {
        assert(at(i)==a && at(i+1)==b);
        assert(at(i+2)==c && at(i+3)==d);
    }
    assert(at(8)==0x2108 && at(9)==0x2108);
}

static void four_bit(void) {
    texture[0]=0x12;
    texture[1]=0x34;
    FcPolygon f=rectangle();
    f.style=0x80;
    f.format=3;
    fc_draw_polygon(&f);
    assert(at(0)==0x2108 && at(9)==0x2108);
    for (unsigned i=1;i<=5;i+=4) {
        assert(at(i)==0x003f && at(i+1)==0x07c0);
        assert(at(i+2)==0xf800 && at(i+3)==0xffff);
    }
    for (unsigned mode=0;mode<4;mode++) {
        f=rectangle();
        f.style=0x88;
        f.format=3;
        f.blend=(uint8_t)mode;
        fc_draw_polygon(&f);
        if (mode==1) rows(0x1093,0x07c0,0xf800,0x8c53);
        else if (mode==2) rows(0x211f,0x27c8,0xf908,0xffdf);
        else rows(0x2100,0x2008,0x0108,0);
    }
}

static void eight_bit(void) {
    texture[0]=1;
    texture[1]=2;
    texture[2]=0;
    texture[3]=4;
    FcPolygon f=rectangle();
    fc_draw_polygon(&f);
    rows(0x1093,0x07c0,0x2108,0x8c53);
    f=rectangle();
    f.style=0xb0;
    fc_draw_polygon(&f);
    rows(0x001f,0x07c0,0x2108,0xffdf);
    f=rectangle();
    f.style=0xb8;
    f.blend=1;
    fc_draw_polygon(&f);
    rows(0x1093,0x07c0,0x2108,0x8c53);
}

static void clipped(void) {
    FcPolygon f=rectangle();
    f.top=-1;
    for (unsigned i=0;i<4;i++) {
        f.vertices[i].x=i==1 || i==2?6:-2;
        f.vertices[i].y=i<2?-1:2;
        f.vertices[i].u=i==1 || i==2?8:0;
        f.vertices[i].v=i<2?0:3;
        texture[256+2+i]=(uint8_t)(1+i);
        texture[512+2+i]=(uint8_t)(1+i);
    }
    fc_draw_polygon(&f);
    rows(0x1093,0x07c0,0xf800,0x8c53);
}

static void colors(void) {
    FcPolygon f=rectangle();
    f.style=4;
    fc_draw_polygon(&f);
    rows(0xffdf,0xffdf,0xffdf,0xffdf);
    for (unsigned blend=0;blend<4;blend++) {
        f=rectangle();
        f.style=12;
        f.blend=(uint8_t)blend;
        fc_draw_polygon(&f);
        uint16_t color=blend==1?0x8c53:blend==2?0xffdf:0;
        rows(color,color,color,color);
    }

    /* The red level increases by four per pixel, starting at zero. */
    f=rectangle();
    f.style=0x54;
    for (unsigned i=0;i<4;i++) {
        f.vertices[i].red=i==1 || i==2?16:0;
        f.vertices[i].green=8;
        f.vertices[i].blue=12;
    }
    fc_draw_polygon(&f);
    rows(0x0083,0x0883,0x1083,0x1883);
}

static void split(void) {
    /* The opposite corner lies above both neighbors. Both triangles
       use the first color slot even though their position slots differ. */
    FcPolygon f=rectangle();
    f.style=4;
    f.vertices[1].y=2;
    f.vertices[2].y=0;
    f.vertices[0].red=4;
    f.vertices[0].green=8;
    f.vertices[0].blue=12;
    fc_draw_polygon(&f);
    for (unsigned x=0;x<4;x++) {
        assert(at(x)==0x2108);
        assert(at(x+4)==0x0883);
    }
}

static void texture_top_clip(void) {
    /* The second edge moves twice as far as the first clipped row
       would suggest. Its texture coordinates still advance once. */
    FcPolygon f=rectangle();
    f.count=3;
    f.top=-1;
    f.bottom=1;
    f.style=0xd8;
    f.blend=3;
    f.vertices[0].y=-1;
    f.vertices[1].y=1;
    f.vertices[2].x=0;
    f.vertices[2].y=1;
    for (unsigned i=0;i<3;i++) f.vertices[i].u=0;
    texture[0]=1;
    fc_draw_polygon(&f);
    for (unsigned x=0;x<4;x++) {
        assert(at(x)==0x2100);
        assert(at(x+4)==0x2108);
    }
}

int main(void) {
    set(palette+2,0x003f);
    set(palette+4,0x07c0);
    set(palette+6,0xf800);
    set(palette+8,0xffff);
    four_bit();
    eight_bit();
    clipped();
    colors();
    split();
    texture_top_clip();
    return 0;
}
