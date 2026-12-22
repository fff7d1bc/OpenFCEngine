/* Only the values consumed after HD packet decoding. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "rendering/opengl/shadow.h"
struct draw {unsigned first,count;uint32_t glow_packet;};
struct vertex {float x,y,r,g,b;struct fc_shadow_vertex shadow;};
#include "rendering/opengl/glow_fade.h"

enum { COLS=4, TILES=2*COLS, N=TILES+FC_GLOW_WEDGES };
static struct fc_terrain_polygon faces[TILES];
static struct fc_terrain_pass pass={0x20000,TILES,faces};
static struct draw draws[N];
static uint16_t order[N];
static struct vertex vertices[N*6];

/* Two rows of tiles. The painter's order places a complete radial
   effect between them. The shared edge slopes in screen space. */
static void setup(float scale){
    memset(vertices,0,sizeof vertices);
    for(unsigned i=0;i<N;i++){
        struct draw *d=&draws[i];
        d->first=6*i;
        d->glow_packet=pass.base+FC_DRAW_PACKET_BYTES*i;
        struct vertex *v=vertices+d->first;
        if(i<TILES){
            d->count=6;
            order[i<COLS?i:i+FC_GLOW_WEDGES]=i;
            unsigned col=i%COLS,line=i/COLS;
            faces[i].count=4;
            for(unsigned j=0;j<4;j++){
                int x=col+(j>=2),z=line+(j==0 || j==3);
                faces[i].p[j]=(struct fc_terrain_corner){x*8192,0,z*8192,10800-400*z-10*x};
                v[j==3?5:j]=(struct vertex){.x=scale*(500+200*x),.y=scale*(750+150*z+2*x)};
            }
            v[3]=v[0];v[4]=v[2];
        }else{
            d->count=3;
            order[i-COLS]=i;
            v[0]=(struct vertex){.x=900*scale,.y=720*scale,.r=1};
            for(unsigned j=0;j<2;j++){
                float a=(float)((i-TILES+j)%FC_GLOW_WEDGES)*6.283185307f/FC_GLOW_WEDGES;
                v[1+j]=(struct vertex){.x=(900+roundf(cosf(a)*300))*scale,
                                       .y=(720+roundf(sinf(a)*300))*scale};
            }
        }
    }
}

static void unchanged(const uint16_t *list){
    struct vertex old[N*6];
    memcpy(old,vertices,sizeof old);
    assert(!fc_glow_fade(&pass,draws,vertices,N,list,1));
    assert(!memcmp(old,vertices,sizeof old));
}

int main(void){
    for(int k=1;k<=2;k++){
        float scale=k*0.5625f;
        setup(scale);
        unchanged(NULL);
        assert(fc_glow_fade(&pass,draws,vertices,N,order,scale)==1);
        unsigned below=0;
        for(unsigned i=0;i<N;i++)for(unsigned j=0;j<draws[i].count;j++){
            const struct vertex *v=vertices+draws[i].first+j;
            const float *s=v->shadow.surface;
            if(i<TILES){assert(!s[3]);continue;}
            assert(s[3]==-1 && s[1]==0 && s[2]==0);
            float expected=(904*scale+0.01f*(v->x-900*scale)-v->y)/(45*scale*sqrtf(1.0001f));
            assert(fabsf(s[0]-expected)<0.001f);
            if(!j)assert(s[0]>1);
            below+=s[0]<0;
        }
        assert(below);
    }
    puts("PASS continuous terrain crossing in effective order, 1080p and 4K distances");

    setup(1);
    assert(!fc_glow_fade(NULL,draws,vertices,N,order,1));
    assert(!fc_glow_fade(&pass,draws,vertices,N-1,order,1));
    setup(1);draws[COLS+1].glow_packet=0;unchanged(order);  /* gap */
    setup(1);draws[COLS].glow_packet=0;unchanged(order);    /* incomplete span */
    setup(1);faces[1].p[0].depth--;unchanged(order);
    setup(1);faces[1].p[0].y=256;unchanged(order);
    setup(1);faces[1].p[0].x++;unchanged(order);
    setup(1);faces[1].p[2].depth=0;unchanged(order);
    setup(1);faces[1].count=3;unchanged(order);
    setup(1);
    for(unsigned i=0;i<TILES;i++)for(unsigned j=0;j<6;j++){
        struct vertex *v=vertices+draws[i].first+j;
        if(v->x==900 && v->y==904)v->y+=8;
    }
    unchanged(order); /* a connected but bent crossing */
    puts("PASS incomplete, malformed, nonplanar, mismatched and bent terrain keeps original");

    struct vertex *fan=vertices+draws[TILES].first;
    setup(1);draws[TILES+4].glow_packet++;unchanged(order);
    setup(1);fan[2].x++;unchanged(order);
    setup(1);fan[6].b=1;unchanged(order);
    setup(1);fan[2].shadow.ids[0]=FC_SHADOW_FAN;unchanged(order);
    setup(1);fan[6].shadow.ids[0]=1;unchanged(order);
    setup(1);fan[1].shadow.surface[3]=1;unchanged(order);
    puts("PASS incomplete or unrelated effects and shadow overlaps keep original vertices");
}
