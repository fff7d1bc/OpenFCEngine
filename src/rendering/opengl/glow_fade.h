#ifndef FC_PC_GLOW_FADE_H
#define FC_PC_GLOW_FADE_H
/* The PC sorts each tile as a whole. A radial effect between two rows
   of floor tiles can end at a hard line. Only feather that line when
   both the fan and a continuous crossing can be proven in this view.
   Include after the renderer's struct draw and struct vertex. */
#include <math.h>
#include <stdint.h>
#include "shadow.h"
#include "rendering/rewrite_draw_layout.h"

enum { FC_GLOW_WEDGES=20, FC_GLOW_RINGS=8, FC_GLOW_TILES=192, FC_GLOW_EDGES=32 };

struct glow_corner {
    float x,y;
    const struct fc_terrain_corner *world;
};
struct glow_edge {struct glow_corner a,b;};

static int glow_same(const struct vertex *a,const struct vertex *b){
    return a->x==b->x && a->y==b->y && a->r==b->r && a->g==b->g && a->b==b->b;
}

/* After sorting, the packet key is gone. Check the actual projected
   20-sector circle, including the complete rim and the original packet
   stride. An isolated additive triangle or a star cannot qualify. */
static float glow_radius(struct vertex *ring[],float scale){
    const struct vertex *center=ring[0],*rim=center+1;
    float radius=hypotf(rim->x-center->x,rim->y-center->y);
    if(radius<64*scale)return 0;
    for(unsigned i=0;i<FC_GLOW_WEDGES;i++){
        const struct vertex *v=ring[i],*a=v+1,*b=v+2,*next=ring[(i+1)%FC_GLOW_WEDGES];
        if(!glow_same(v,center) || !glow_same(b,next+1) ||
           a->r!=rim->r || a->g!=rim->g || a->b!=rim->b)return 0;
        for(unsigned j=0;j<3;j++){
            const struct fc_shadow_vertex *s=&v[j].shadow;
            if(s->surface[3] || s->ids[0] || s->ids[1] || s->ids[2] || s->ids[3])return 0;
        }
        float x=a->x-center->x,y=a->y-center->y;
        /* Projected rim samples round to integral source coordinates.
           A regular wedge has a chord of 2R sin(pi/20). */
        if(fabsf(hypotf(x,y)-radius)>2*scale ||
           fabsf(hypotf(b->x-a->x,b->y-a->y)-0.312869f*radius)>3*scale ||
           x*(b->y-center->y)<=y*(b->x-center->x))return 0;
    }
    return radius;
}

static int glow_join(struct glow_corner a,struct glow_corner b){
    const struct fc_terrain_corner *p=a.world,*q=b.world;
    return a.x==b.x && a.y==b.y && p->x==q->x && p->y==q->y &&
           p->z==q->z && p->depth==q->depth;
}

static float glow_side(struct glow_corner a,struct glow_corner b,float x,float y){
    return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);
}

/* Only a level quad with an unambiguous near (far) edge can precede
   (follow) the fan. Orient every matching edge toward the same side. */
static int glow_tile(struct glow_edge *out,const struct fc_terrain_polygon *face,
                     const struct vertex *v,int before,const struct vertex *center,float radius){
    if(face->count!=4)return 0;
    struct glow_corner p[4];
    for(unsigned i=0;i<4;i++){
        const struct fc_terrain_corner *w=&face->p[i];
        if(w->y!=face->p[0].y || w->depth<=0)return 0;
        const struct vertex *q=&v[i==3?5:i];
        p[i]=(struct glow_corner){q->x,q->y,w};
    }
    for(unsigned i=0;i<4;i++){
        struct glow_corner a=p[i],b=p[(i+1)%4],c=p[(i+2)%4],d=p[(i+3)%4];
        int lo=a.world->depth,hi=b.world->depth;
        if(lo>hi){int tmp=hi;hi=lo;lo=tmp;}
        if(before?(c.world->depth<=hi || d.world->depth<=hi)
                 :(c.world->depth>=lo || d.world->depth>=lo))continue;
        if((a.x<center->x-radius && b.x<center->x-radius) ||
           (a.x>center->x+radius && b.x>center->x+radius) ||
           (a.y<center->y-radius && b.y<center->y-radius) ||
           (a.y>center->y+radius && b.y>center->y+radius))return 0;
        if(glow_side(a,b,center->x,center->y)<0){struct glow_corner swap=a;a=b;b=swap;}
        float sign=before?1.f:-1.f;
        if(sign*glow_side(a,b,c.x,c.y)<=0 || sign*glow_side(a,b,d.x,d.y)<=0)return 0;
        *out=(struct glow_edge){a,b};
        return 1;
    }
    return 0;
}

/* The common edges must form one straight, connected chain. Endpoints
   may differ from the fitted line by projection rounding only. */
static int glow_span(struct glow_edge *edges,unsigned count,float scale,
                     const struct vertex *center,float radius,struct glow_edge *span,float *width){
    if(!count)return 0;
    struct glow_corner a=edges[0].a,b=edges[0].b;
    for(unsigned i=1;i<count;i++){
        unsigned j=i;
        for(;j<count;j++){
            if(glow_join(edges[j].a,b)){b=edges[j].b;break;}
            if(glow_join(edges[j].b,a)){a=edges[j].a;break;}
        }
        if(j==count)return 0;
        struct glow_edge swap=edges[i];edges[i]=edges[j];edges[j]=swap;
    }
    float x=b.x-a.x,y=b.y-a.y,length=hypotf(x,y);
    if(length<=0)return 0;
    for(unsigned i=0;i<count;i++){
        struct glow_corner c=edges[i].a,d=edges[i].b;
        if((d.x-c.x)*x+(d.y-c.y)*y<=0 ||
           fabsf(glow_side(a,b,c.x,c.y))>2*scale*length ||
           fabsf(glow_side(a,b,d.x,d.y))>2*scale*length)return 0;
    }
    float across=glow_side(a,b,center->x,center->y)/length;
    if(across<=0 || across>=radius)return 0;
    /* Limit the ramp to 3% of view height and 15% of the radius.
       Keep the bright centre intact and taper near a tangent. */
    float band=fminf(57.6f*scale,fminf(0.15f*radius,0.5f*fminf(across,radius-across)));
    if(band<scale)return 0;
    float along=((center->x-a.x)*x+(center->y-a.y)*y)/length;
    float extent=sqrtf(radius*radius-(across-band)*(across-band));
    if(along<extent || length-along<extent)return 0;
    *span=(struct glow_edge){a,b};
    *width=band*length;
    return 1;
}

static int glow_crossing(const struct fc_terrain_pass *pass,const struct draw *draws,
                         struct vertex *vertices,unsigned count,const uint16_t *order,
                         unsigned first,struct vertex *ring[],float radius,float scale){
    struct glow_edge early[FC_GLOW_TILES],common[FC_GLOW_EDGES];
    unsigned n=0,m=0;
    for(unsigned i=0;i<count;i++){
        const struct draw *d=&draws[order?order[i]:i];
        if(d->count!=6 || d->glow_packet<pass->base)continue;
        uint32_t off=d->glow_packet-pass->base;
        if(off%FC_DRAW_PACKET_BYTES || off/FC_DRAW_PACKET_BYTES>=pass->count)continue;
        const struct fc_terrain_polygon *face=&pass->faces[off/FC_DRAW_PACKET_BYTES];
        struct glow_edge e;
        if(!glow_tile(&e,face,vertices+d->first,i<first,ring[0],radius))continue;
        if(i<first){
            if(n==FC_GLOW_TILES)return 0;
            early[n++]=e;
        }else for(unsigned j=0;j<n;j++){
            if(!glow_join(e.a,early[j].a) || !glow_join(e.b,early[j].b))continue;
            if(m==FC_GLOW_EDGES)return 0;
            common[m++]=e;
        }
    }
    struct glow_edge edge;
    float width;
    if(!glow_span(common,m,scale,ring[0],radius,&edge,&width))return 0;
    for(unsigned i=0;i<FC_GLOW_WEDGES;i++)for(unsigned j=0;j<3;j++){
        struct vertex *v=ring[i]+j;
        v->shadow.surface[0]=glow_side(edge.a,edge.b,v->x,v->y)/width;
        v->shadow.surface[3]=-1.f;
    }
    return 1;
}

/* Decode once in the actual HD draw order. Only the resulting signed
   vertex distances survive for a held Pause comparison. */
static unsigned fc_glow_fade(const struct fc_terrain_pass *pass,const struct draw *draws,
                             struct vertex *vertices,unsigned count,const uint16_t *order,float scale){
    if(!pass || !pass->base || !pass->faces || !pass->count || !(scale>0))return 0;
    unsigned tested=0,faded=0;
    for(unsigned i=0;i+FC_GLOW_WEDGES<=count && tested<FC_GLOW_RINGS;i++){
        const struct draw *start=&draws[order?order[i]:i];
        uint32_t va=start->glow_packet;
        if(start->count!=3 || va<pass->base ||
           (va-pass->base)/FC_DRAW_PACKET_BYTES<pass->count)continue;
        struct vertex *ring[FC_GLOW_WEDGES];
        unsigned j=0;
        for(;j<FC_GLOW_WEDGES;j++){
            const struct draw *d=&draws[order?order[i+j]:i+j];
            if(d->count!=3 || !d->glow_packet || d->glow_packet!=va+j*FC_DRAW_PACKET_BYTES)break;
            ring[j]=vertices+d->first;
        }
        if(j!=FC_GLOW_WEDGES)continue;
        float radius=glow_radius(ring,scale);
        if(!radius)continue;
        tested++;
        faded+=glow_crossing(pass,draws,vertices,count,order,i,ring,radius,scale);
        i+=FC_GLOW_WEDGES-1;
    }
    return faded;
}
#endif
