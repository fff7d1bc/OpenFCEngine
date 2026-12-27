/* Packet preparation leaves visible vertices in screen pixels and
   preserves rejected records for other users of the list. */
#include "rendering/software/packet.h"
#include <assert.h>
#include <string.h>

static void vertices(void) {
    FcPacketBounds b;
    FcDrawPacket p={
        .style=0xb4,.palette=0x10000,.color={{0,0,64,128}},
        .xy={{4,2800},{80,-3},{12,-3},{40,100}}
    };
    assert(fc_packet_prepare(&p,4,1,480,&b));
    assert(b.count==4 && b.first==1 && b.top==-1 && b.bottom==480);
    assert(p.xy[0].y==700 && p.xy[1].y==-1 && p.xy[2].x==3);
    assert(p.style==0xa4 && p.color[0].level==64 && p.palette==0xe000);

    p=(FcDrawPacket){.style=0xd3,.palette=0x8000,
        .color={{0,0,64,128},{0,16,16,16},{0,255,255,255},{0,11,11,11}},
        .xy={{0,0},{16,80},{32,0}}};
    assert(fc_packet_prepare(&p,4,1,480,&b));
    assert(p.style==0xc3 && p.palette==0x4000);
    assert(p.color[0].level==64 && p.color[1].level==16 &&
           p.color[2].level==255 && p.color[3].level==11);

    p=(FcDrawPacket){.style=0x22,.color={{255,0,0,0}},.xy={{4,44},{7,16}}};
    assert(!fc_packet_prepare(&p,4,0,480,&b));
    assert(p.xy[0].x==4 && p.xy[1].y==16 && !p.palette);
    p.xy[1].x=8;
    assert(fc_packet_prepare(&p,4,0,480,&b));
    assert(p.palette==63*512 && b.first==1 && b.top==4 && b.bottom==11);
    p=(FcDrawPacket){.style=1,.xy={{2560,0}}};
    assert(!fc_packet_prepare(&p,4,0,480,&b));
    p.xy[0].x=2559;
    p.xy[0].y=1920;
    assert(!fc_packet_prepare(&p,4,0,480,&b));

    p=(FcDrawPacket){.style=3,.xy={{0,0},{3999,100},{16,200}}};
    assert(!fc_packet_prepare(&p,4,0,480,&b));
    p.xy[1].x=3998;
    assert(fc_packet_prepare(&p,4,0,480,&b));
}

static void sprites(void) {
    const int origin[]={-4,-5,-5,-5,-7,-9,-11,-11,-12,-14,-7};
    const int width[]={7,8,10,11,14,17,21,22,24,28,7};
    for (unsigned mode=0;mode<sizeof width/sizeof width[0];mode++) {
        FcDrawPacket p={.style=0x85,.xy={{-7,0}},.uv={{252,253},{7,7}}};
        FcPacketBounds b;
        assert(fc_packet_prepare(&p,mode,1,12,&b));
        assert(b.first==0 && b.count==4 && b.top==0 && b.bottom==(width[mode]>12?12:width[mode]));
        assert(p.xy[0].x==origin[mode] && p.xy[1].x==origin[mode]+width[mode]);
        assert(p.xy[2].y==width[mode] && p.xy[3].x==origin[mode]);
        assert(p.uv[1].u==3 && p.uv[1].v==253 && p.uv[2].u==3 && p.uv[2].v==4);
        assert(p.uv[3].u==252 && p.uv[3].v==4);
    }
    FcDrawPacket unscaled={.style=0x86,.xy={{-1,2}},.uv={{5,6},{7,0}}};
    FcPacketBounds b;
    assert(fc_packet_prepare(&unscaled,9,0,12,&b));
    assert(unscaled.xy[1].x==6 && b.top==2 && b.top==b.bottom);
}

enum { WIDTH=7, HEIGHT=6, PITCH=18 };
static uint8_t bytes[HEIGHT*PITCH+2];
static FcRasterTarget target={.pixels=bytes+1,.pitch=PITCH,.width=WIDTH,.height=HEIGHT};

static uint16_t at(int x,int y) {
    uint8_t *p=target.pixels+y*PITCH+2*x;
    return (uint16_t)(p[0]+256*p[1]);
}

static void points(void) {
    FcPacketBounds b={.count=1};
    FcDrawPacket p={.style=9,.blend=2,.xy={{1,2}},.color={{0,127,64,4}}};
    const int sizes[]={1,0,2,0,2,3,3,0,4,4,0};
    for (unsigned mode=0;mode<sizeof sizes/sizeof sizes[0];mode++) {
        memset(bytes,255,sizeof bytes);
        fc_packet_primitive(&target,&p,&b,mode,1,NULL);
        int size=sizes[mode];
        for (int y=0;y<HEIGHT;y++)
            for (int x=0;x<PITCH/2;x++)
                assert(at(x,y)==(x>=1 && x<1+size && y>=2 && y<2+size?0x3de:0xffff));
        assert(bytes[0]==255 && bytes[sizeof bytes-1]==255);
    }
}

static void boxes(void) {
    FcDrawPacket p={.style=5,.xy={{-1,1},{5,6}},.color={{0,255,64,4}}};
    FcPacketBounds b={0};
    memset(bytes,0,sizeof bytes);
    fc_packet_primitive(&target,&p,&b,4,1,NULL);
    assert(at(0,0)==0 && at(0,1)==0xfc01 && at(3,5)==0xfc01 && at(4,5)==0);
    p.style|=8;
    fc_packet_primitive(&target,&p,&b,4,1,NULL);
    assert(at(3,5)==0xfc01);
    p.blend=2;
    fc_packet_primitive(&target,&p,&b,4,1,NULL);
    assert(at(3,5)==0xffc2);
    p=(FcDrawPacket){.style=5,.xy={{2,2},{1,1}},.color={{0,255,0,0}}};
    memset(bytes,0,sizeof bytes);
    fc_packet_primitive(&target,&p,&b,0,0,NULL);
    assert(at(1,1)==0x7c00 && !at(2,1) && !at(1,2));
    p.style|=8;
    p.color[0].red=0;
    p.color[0].blue=255;
    fc_packet_primitive(&target,&p,&b,0,0,NULL);
    assert(at(1,1)==0x3c0f);
}

static void lines(void) {
    uint32_t inverse[5]={[4]=0x10000000};
    FcDrawPacket p={.style=2,.xy={{1,1},{4,2}},.color={{0,255,0,0}}};
    FcPacketBounds b={0,2,1,2};
    memset(bytes,0,sizeof bytes);
    fc_packet_primitive(&target,&p,&b,4,1,inverse);
    assert(at(1,1)==0xf800 && at(2,1)==0xf800 && at(3,2)==0xf800 && !at(4,2));
    p=(FcDrawPacket){.style=10,.blend=2,.xy={{2,4},{4,1}},.color={{0,0,64,0}}};
    b=(FcPacketBounds){1,2,1,4};
    fc_packet_primitive(&target,&p,&b,4,1,inverse);
    assert(at(4,1)==0x0400 && at(3,2)==0xfc00 && at(3,3)==0x0400 && !at(2,4));
}

int main(void) {
    vertices();
    sprites();
    points();
    boxes();
    lines();
    return 0;
}
