#ifndef FC_TEXTURE_SCALE_H
#define FC_TEXTURE_SCALE_H

#include <stdint.h>
#include "texture_mode.h"

/* Texture reconstruction is entirely in source space, before lighting.
   A page is 256 x 256 RGB555 pixels. All coverage and half-blend decisions
   still belong to the indexed PC draw. These classes prevent those pixels
   from contributing colour to the other side of a cutout. */
enum { FC_PAGE_SIDE=256, FC_PAGE_PIXELS=256*256 };

typedef struct fc_art_pixel {
    int r,g,b;
} fc_art_pixel;

static inline fc_art_pixel fc_art_rgb(uint16_t c) {
    return (fc_art_pixel){ (c>>10)&31, (c>>5)&31, c&31 };
}

static inline unsigned fc_art_dist(fc_art_pixel a,fc_art_pixel b) {
    int r=a.r-b.r, g=a.g-b.g, blue=a.b-b.b;
    return (unsigned)(2*r*r+3*g*g+blue*blue);
}

static inline int fc_art_class(const uint16_t *src,const uint8_t *index,
                               const uint8_t *neutral,int offset) {
    unsigned i=index[offset];
    if (!i || !src[offset]) return 0;
    return 1+(src[offset]>>15)+((neutral[2*i]&32)>>4);
}

static inline fc_art_pixel fc_art_tap(const uint16_t *src,const uint8_t *index,
                                     const uint8_t *neutral,int center,int other,int group) {
    return fc_art_rgb(src[fc_art_class(src,index,neutral,other)==group?other:center]);
}

/* Sharpen the centre with a small, bounded unsharp mask in five-bit
   channels. Never brighten a local maximum or darken a local minimum. */
static inline int fc_art_boost(int v,int left,int right,int up,int down) {
    int delta=4*v-left-right-up-down;
    if (delta>0) {
        int high=left>right?left:right;
        if (up>high) high=up;
        if (down>high) high=down;
        int step=(delta+8)/16;
        if (step>2) step=2;
        return high<=v?0:high-v<step?high-v:step;
    }
    int low=left<right?left:right;
    if (up<low) low=up;
    if (down<low) low=down;
    int step=(8-delta)/16;
    if (step>2) step=2;
    return low>=v?0:v-low<step?low-v:-step;
}

/* Recover the steep part of an already shaded edge. A stroke can be as
   narrow as one PC texel. Keep both sides anchored to observed colours,
   ignore low contrast, and limit every adjustment to four 5-bit steps.
   The support stays within the same one-pixel apron as the base filter. */
static inline int fc_art_steepen(int v,int a,int l,int r,int t,int b) {
    int lo=a,hi=a;
    if(l<lo)lo=l;
    if(l>hi)hi=l;
    if(r<lo)lo=r;
    if(r>hi)hi=r;
    if(t<lo)lo=t;
    if(t>hi)hi=t;
    if(b<lo)lo=b;
    if(b>hi)hi=b;
    int span=hi-lo;
    if(span<=5 || v<=lo || v>=hi)return v;
    int gain=span<13?span-5:8;
    int offset=(2*v-hi-lo)*gain;
    int step=offset<0?-((8-offset)/16):(offset+8)/16;
    if(step>4)step=4;
    if(step< -4)step= -4;
    int q=v+step;
    return q<lo?lo:q>hi?hi:q;
}

/* Blend between bilinear and two planar triangles. The smoother diagonal
   gets the larger weight. Equal gradients reproduce bilinear exactly.
   Distances are in 1/8 source pixel units, weights sum to 256. */
static inline int fc_art_cross(fc_art_pixel a,fc_art_pixel b,
                               fc_art_pixel c,fc_art_pixel d) {
    int ad=(int)fc_art_dist(a,d);
    int bc=(int)fc_art_dist(b,c);
    return 192*(bc-ad)/(ad+bc+32);
}

static inline uint16_t fc_art_sample(fc_art_pixel a,fc_art_pixel b,fc_art_pixel c,
                                      fc_art_pixel d,int cross,int x,int y) {
    int w=4*x*y;
    if (cross>0) w+=(((x<y?x:y)*32-w)*cross+128)/256;
    else w-=(w*(-cross)+128)/256;
    int bx=x*32-w,cy=y*32-w,base=256-bx-cy-w;
    int r=(base*a.r+bx*b.r+cy*c.r+w*d.r+128)>>8;
    int g=(base*a.g+bx*b.g+cy*c.g+w*d.g+128)>>8;
    int blue=(base*a.b+bx*b.b+cy*c.b+w*d.b+128)>>8;
    return (uint16_t)((r<<10)|(g<<5)|blue);
}

/* Write a tightly packed (256*scale)^2 image. Every output depends on at
   most one source texel in each direction. The draw path uses that bound
   to exclude samples crossing a face's atlas rectangle. No new sprites,
   translucent pixels or silhouettes are introduced here. */
static inline void fc_art_enlarge(uint16_t *dst,const uint16_t *src,
                                   const uint8_t *index,const uint8_t *neutral,
                                   int mode) {
    int scale=(int)fc_texture_scale(mode);
    if (scale!=2 && scale!=4) return;
    int stride=FC_PAGE_SIDE*scale;
    for (int y=0;y<FC_PAGE_SIDE;y++) for (int x=0;x<FC_PAGE_SIDE;x++) {
        int i=y*FC_PAGE_SIDE+x;
        uint16_t *out=dst+scale*(y*stride+x);
        int group=fc_art_class(src,index,neutral,i);
        if (!group) {
            for (int u=0;u<scale;u++) for (int v=0;v<scale;v++) out[v*stride+u]=src[i];
            continue;
        }
        int dx[2]={x?-1:0,x<255?1:0};
        int dy[2]={y?-256:0,y<255?256:0};
        fc_art_pixel a=fc_art_rgb(src[i]), h[2],v[2];
        for (int j=0;j<2;j++) {
            h[j]=fc_art_tap(src,index,neutral,i,i+dx[j],group);
            v[j]=fc_art_tap(src,index,neutral,i,i+dy[j],group);
        }
        fc_art_pixel center=a;
        if (mode==FC_TEXTURE_4X_SHARP) {
            center.r+=fc_art_boost(a.r,h[0].r,h[1].r,v[0].r,v[1].r);
            center.g+=fc_art_boost(a.g,h[0].g,h[1].g,v[0].g,v[1].g);
            center.b+=fc_art_boost(a.b,h[0].b,h[1].b,v[0].b,v[1].b);
        }
        for (int sy=0;sy<2;sy++) for (int sx=0;sx<2;sx++) {
            fc_art_pixel b=h[sx], c=v[sy];
            fc_art_pixel d=fc_art_tap(src,index,neutral,i,i+dx[sx]+dy[sy],group);
            int cross=fc_art_cross(a,b,c,d);
            for (int j=0;j<scale/2;j++) for (int k=0;k<scale/2;k++) {
                int px=sx?scale/2+k:scale/2-1-k;
                int py=sy?scale/2+j:scale/2-1-j;
                uint16_t color=fc_art_sample(center,b,c,d,cross,
                    (2*k+1)*4/scale,(2*j+1)*4/scale);
                if(mode==FC_TEXTURE_4X_SHARP){
                    fc_art_pixel q=fc_art_rgb(color);
                    q.r=fc_art_steepen(q.r,a.r,h[0].r,h[1].r,v[0].r,v[1].r);
                    q.g=fc_art_steepen(q.g,a.g,h[0].g,h[1].g,v[0].g,v[1].g);
                    q.b=fc_art_steepen(q.b,a.b,h[0].b,h[1].b,v[0].b,v[1].b);
                    color=(uint16_t)(q.r<<10 | q.g<<5 | q.b);
                }
                out[py*stride+px]=color;
            }
        }
    }
}

#endif
