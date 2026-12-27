#ifndef FC_PC_OCCLUSION_ORDER_H
#define FC_PC_OCCLUSION_ORDER_H
/* Whole-face sort keys can swap visibility at the end of a lift or
   the edge of a purchase sign as the camera turns. Resolve only known
   opaque pairs on the HD draw list. Keep the software draw order. */
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "occlusion.h"

enum occlusion_relation { OCC_SEPARATE, OCC_NEARER, OCC_FARTHER, OCC_KEEP };
struct occlusion_point {double x,y;};
struct occlusion_draw {
    float x[4],y[4],left,right,top,bottom;
    struct fc_occlusion_tag tag;
    unsigned char count;
};

static double occlusion_area(struct occlusion_point a,struct occlusion_point b,struct occlusion_point c){
    return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
}

/* Clip one projected triangle to the other. The intersection has at
   most six vertices. Shared edges alone impose no order. */
static unsigned occlusion_intersection(struct occlusion_point out[8],const struct occlusion_point a[3],
                                  const struct occlusion_point b[3],double sign){
    struct occlusion_point tmp[8],*src=tmp,*dst=out;
    memcpy(src,a,3*sizeof *a);
    unsigned n=3;
    for(unsigned edge=0;edge<3;edge++){
        unsigned m=0;
        struct occlusion_point x=b[edge],y=b[(edge+1)%3],p=src[n-1];
        double d=sign*occlusion_area(x,y,p);
        for(unsigned j=0;j<n;j++){
            struct occlusion_point q=src[j];
            double e=sign*occlusion_area(x,y,q);
            if((d<0 && e>0) || (d>0 && e<0)){
                double t=d/(d-e);
                dst[m++]=(struct occlusion_point){p.x+t*(q.x-p.x),p.y+t*(q.y-p.y)};
            }
            if(e>=0)dst[m++]=q;
            p=q;d=e;
        }
        if(m<3)return 0;
        n=m;struct occlusion_point *swap=src;src=dst;dst=swap;
    }
    double area=0;
    for(unsigned i=2;i<n;i++)area+=occlusion_area(out[0],out[i-1],out[i]);
    return fabs(area)>1e-6?n:0;
}

static double occlusion_inverse_z(const struct occlusion_point tri[3],struct occlusion_point p,
                             const int16_t z[4],unsigned k,double area){
    return (occlusion_area(tri[1],tri[2],p)/z[0]+occlusion_area(tri[2],tri[0],p)/z[k]+
            occlusion_area(tri[0],tri[1],p)/z[k+1])/area;
}
static enum occlusion_relation occlusion_compare(const struct occlusion_draw *a,const struct occlusion_draw *b){
    /* A HUD shift is applied later, and can change in the Pause preview. */
    if(b->tag.role==OCC_HUD)return OCC_KEEP;
    if(a->right<=b->left || a->left>=b->right || a->bottom<=b->top || a->top>=b->bottom)
        return OCC_SEPARATE;
    enum occlusion_relation result=OCC_SEPARATE;
    for(unsigned i=1;i+1<a->count;i++){
        struct occlusion_point u[]={{a->x[0],a->y[0]},{a->x[i],a->y[i]},{a->x[i+1],a->y[i+1]}};
        double ua=occlusion_area(u[0],u[1],u[2]);
        if(!ua)continue;
        for(unsigned j=1;j+1<b->count;j++){
            struct occlusion_point v[]={{b->x[0],b->y[0]},{b->x[j],b->y[j]},{b->x[j+1],b->y[j+1]}};
            double va=occlusion_area(v[0],v[1],v[2]);
            if(!va)continue;
            struct occlusion_point hit[8];
            unsigned n=occlusion_intersection(hit,u,v,va>0?1:-1);
            if(!n)continue;
            if(a->tag.role==OCC_SIGN){
                /* The sign is planted slightly into its floor. Only
                   higher terrain may conceal it. Leave that floor alone. */
                if((b->tag.role!=OCC_WALL && b->tag.role!=OCC_LEDGE) ||
                   b->tag.height<=a->tag.height)return OCC_KEEP;
            }else if(a->tag.role!=OCC_DECK || b->tag.role!=OCC_WALL)return OCC_KEEP;
            /* Reciprocal Z is affine over a projected triangle. Its
               difference has extrema at these vertices. Require agreement
               across both triangles. Allow eight depth units for rounding.
               |1/x - 1/y| <= 8 is equivalent to |x-y| <= 8*x*y.
               At equality, allow for roundoff in both weighted sums
               before subtracting nearly equal reciprocal depths. */
            for(unsigned k=0;k<n;k++){
                double x=occlusion_inverse_z(u,hit[k],a->tag.depth,i,ua);
                double y=occlusion_inverse_z(v,hit[k],b->tag.depth,j,va);
                if(x<=0 || y<=0 || fabs(x-y)<=8*x*y+32*DBL_EPSILON*(x+y))return OCC_KEEP;
                enum occlusion_relation here=x>y?OCC_NEARER:OCC_FARTHER;
                if(result!=OCC_SEPARATE && result!=here)return OCC_KEEP;
                result=here;
            }
        }
    }
    return result;
}

/* A sign can overlap both its supporting floor and a higher walkway.
   If the floor prevents drawing the sign earlier, draw the walkway later
   instead. Every draw between the walkway and sign must miss the walkway.
   Scan backwards so adjacent tiles keep their order. */
static int occlusion_cover_sign(const struct occlusion_draw *draws,uint16_t *order,
                                unsigned pos,unsigned floor_index){
    const struct occlusion_draw *sign=draws+order[pos];
    unsigned initial=pos,budget=pos;
    for(unsigned i=floor_index;i>0;){
        i--;
        uint16_t id=order[i];
        const struct occlusion_draw *tile=draws+id;
        if(tile->tag.role==OCC_HUD)break;
        if(tile->tag.role!=OCC_LEDGE || tile->tag.height<=sign->tag.height ||
           occlusion_compare(sign,tile)!=OCC_FARTHER)continue;
        /* At most pos extra overlap checks per sign face, even when
           many ledges project onto the same spot. */
        unsigned j=i+1;
        for(;j<pos;j++){
            if(!budget)return pos!=initial;
            budget--;
            if(occlusion_compare(tile,draws+order[j])!=OCC_SEPARATE)break;
        }
        if(j!=pos)continue;
        memmove(order+i,order+i+1,(pos-i)*sizeof *order);
        order[pos]=id;
        pos--;
    }
    return pos!=initial;
}

/* Insert each face just beyond the last provably misordered surface.
   Never cross another overlapping object, effect, ambiguous surface
   or correctly ordered wall. Keep the source order for conflicts. */
static int occlusion_order(const struct occlusion_draw *draws,unsigned n,uint16_t *order){
    if(n>FC_OCCLUSION_PACKETS)return 0;
    unsigned moving[FC_OCCLUSION_FACES],count=0;
    for(unsigned i=0;i<n;i++){
        order[i]=(uint16_t)i;
        if(draws[i].tag.role!=OCC_DECK && draws[i].tag.role!=OCC_SIGN)continue;
        if(count==FC_OCCLUSION_FACES)return 0;
        moving[count++]=i;
    }
    int changed=0;
    for(unsigned k=0;k<count;k++){
        unsigned id=moving[k],pos=0;
        while(order[pos]!=id)pos++;
        unsigned before=pos,after=pos,floor_index=0;
        for(unsigned j=pos;j>0;j--){
            const struct occlusion_draw *other=draws+order[j-1];
            enum occlusion_relation r=occlusion_compare(draws+id,other);
            if(r==OCC_SEPARATE)continue;
            if(r!=OCC_FARTHER){
                if(draws[id].tag.role==OCC_SIGN && other->tag.role==OCC_LEDGE &&
                   other->tag.height<=draws[id].tag.height)floor_index=j-1;
                break;
            }
            before=j-1;
        }
        /* A sign can recede behind a ledge, never jump in front.
           A moving deck can pass a vertical wall in either direction. */
        for(unsigned j=pos+1;draws[id].tag.role==OCC_DECK && j<n;j++){
            enum occlusion_relation r=occlusion_compare(draws+id,draws+order[j]);
            if(r==OCC_SEPARATE)continue;
            if(r!=OCC_NEARER)break;
            after=j;
        }
        if(before<pos && after>pos)continue;
        if(before<pos){
            memmove(order+before+1,order+before,(pos-before)*sizeof *order);
            order[before]=(uint16_t)id;
        }else if(after>pos){
            memmove(order+pos,order+pos+1,(after-pos)*sizeof *order);
            order[after]=(uint16_t)id;
        }
        if(before<pos || after>pos)changed=1;
        if(floor_index)changed|=occlusion_cover_sign(draws,order,before,floor_index);
    }
    return changed;
}
#endif
