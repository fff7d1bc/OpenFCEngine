#ifndef FC_IMPACT_OVERLAY_H
#define FC_IMPACT_OVERLAY_H
/* The PC sorts a whole quad at its average depth. Adjacent panels of
   a single flat model surface can therefore straddle an impact flash.
   Resolve the flash once at its center. If it belongs in front, restore
   only the part lost to each late panel, immediately after that panel.
   The effect system can also replace those panels with flying fragments
   during the same picture. Those carry the burst's attachment instead.
   The original fan and every intervening object keep their draw order. */
#include "impact_depth.h"
#include "scene_data.h"
#include "rewrite_draw_layout.h"
#include "opengl/occlusion_order.h"

enum { IMPACT_MAX_PANELS=32, IMPACT_MAX_WEDGES=32 };
struct impact_mesh {
    hd_draw *draw;
    hd_vertex *vertex;
    uint16_t *order;
    unsigned draws,vertices,max_draws,max_vertices;
};
struct impact_panel {
    const struct fc_impact_face *face;
    struct occlusion_point p[4];
    unsigned position,corners;
};

static const hd_draw *impact_draw(const struct impact_mesh *mesh,unsigned at){
    return mesh->draw+mesh->order[at];
}
static struct occlusion_point impact_xy(const hd_vertex *v){
    return (struct occlusion_point){v->x,v->y};
}
static int impact_panel_at(const struct impact_mesh *m,const struct fc_impact_pass *pass,
                           unsigned at,struct impact_panel *p){
    const hd_draw *d=impact_draw(m,at);
    if((d->count!=6 && d->count!=3) || !d->world_texture || d->blend!=HD_OPAQUE ||
       d->glow_packet<pass->base)return 0;
    unsigned off=d->glow_packet-pass->base;
    if(off%FC_DRAW_PACKET_BYTES || off/FC_DRAW_PACKET_BYTES>=FC_IMPACT_PACKETS)return 0;
    p->face=pass->face+off/FC_DRAW_PACKET_BYTES;
    if(!p->face->attachment && (!p->face->model || d->count!=6))return 0;
    p->position=at;
    p->corners=d->count==3?3:4;
    for(unsigned i=0;i<p->corners;i++)p->p[i]=impact_xy(m->vertex+d->first+(i==3?5:i));
    /* A folded or edge-on quad can cover one sample twice. */
    double area=occlusion_area(p->p[0],p->p[1],p->p[2]);
    if(p->corners==3)return area!=0;
    for(unsigned i=1;i<4;i++)
        if(area*occlusion_area(p->p[i],p->p[(i+1)%4],p->p[(i+2)%4])<=0)return 0;
    return 1;
}

/* Interpolate reciprocal camera depth over the same two triangles the
   renderer uses. Apply the original face bias only after interpolation. */
static double impact_key(const struct impact_panel *p,struct occlusion_point center){
    for(unsigned i=1;i<=2;i++){
        struct occlusion_point t[]={p->p[0],p->p[i],p->p[i+1]};
        double area=occlusion_area(t[0],t[1],t[2]);
        if(!area || area*occlusion_area(t[0],t[1],center)<0 ||
           area*occlusion_area(t[1],t[2],center)<0 || area*occlusion_area(t[2],t[0],center)<0)continue;
        double inv=occlusion_inverse_z(t,center,p->face->depth,i,area);
        if(inv>0)return 1/inv-p->face->bias;
    }
    return DBL_MAX;
}

/* A shared edge can also be the corner of a building. Require both outer
   edges to continue straight through the join in projection and depth.
   Allow for the original projection rounding to whole source units. */
static int impact_straight(const struct impact_panel *a,unsigned i,unsigned k,
                           const struct impact_panel *b,unsigned j,float scale){
    struct occlusion_point p=a->p[i],mid=a->p[k],q=b->p[j];
    double x=q.x-p.x,y=q.y-p.y,length2=x*x+y*y;
    if(!length2)return 0;
    double t=((mid.x-p.x)*x+(mid.y-p.y)*y)/length2;
    if(t<=0 || t>=1 || fabs(occlusion_area(p,q,mid))>2*scale*sqrt(length2))return 0;
    double inv=(1-t)/a->face->depth[i]+t/b->face->depth[j];
    return fabs(1/inv-a->face->depth[k])<=2;
}
static int impact_corner(const struct impact_panel *a,unsigned i,const struct impact_panel *b,unsigned j){
    return a->p[i].x==b->p[j].x && a->p[i].y==b->p[j].y && a->face->depth[i]==b->face->depth[j];
}
static int impact_join(const struct impact_panel *a,const struct impact_panel *b,float scale){
    if(a->face->model!=b->face->model || a->face->bias!=b->face->bias)return 0;
    for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++){
        if(impact_corner(a,i,b,(j+1)%4) && impact_corner(a,(i+1)%4,b,j))
            return impact_straight(a,(i+3)%4,i,b,(j+2)%4,scale) &&
                   impact_straight(a,(i+2)%4,(i+1)%4,b,(j+3)%4,scale);
    }
    return 0;
}

/* A complete additive fan with a black rim is linear on each wedge.
   Reuse its decoded center color, including any original saturation. */
static const hd_vertex *impact_fan(const struct impact_mesh *m,const struct fc_impact_flash *flash,
                                   unsigned *start){
    if(flash->wedges<4 || flash->wedges>IMPACT_MAX_WEDGES || !flash->first)return NULL;
    unsigned i=0;
    while(i<m->draws && impact_draw(m,i)->glow_packet!=flash->first)i++;
    if(i+flash->wedges>m->draws)return NULL;
    unsigned first=impact_draw(m,i)->first;
    if(first>m->vertices || 3*flash->wedges>m->vertices-first)return NULL;
    const hd_vertex *v=m->vertex+first;
    if(!v->r && !v->g && !v->b)return NULL;
    for(unsigned j=0;j<flash->wedges;j++){
        const hd_draw *d=impact_draw(m,i+j);
        if(d->count!=3 || d->shade!=HD_SOLID || d->blend!=HD_ADD ||
           d->glow_packet!=flash->first+j*FC_DRAW_PACKET_BYTES || d->first!=first+3*j)return NULL;
        const hd_vertex *w=v+3*j,*next=v+3*((j+1)%flash->wedges);
        if(w->x!=v->x || w->y!=v->y || w->r!=v->r || w->g!=v->g || w->b!=v->b ||
           w[1].r || w[1].g || w[1].b || w[2].r || w[2].g || w[2].b ||
           w[2].x!=next[1].x || w[2].y!=next[1].y)return NULL;
        /* Leave a fan with a terrain fade or shadow coordinates intact. */
        for(unsigned k=0;k<3;k++)if(w[k].shadow.surface[3])return NULL;
    }
    *start=i;
    return v;
}

/* Test an early panel or append clipped triangles for a late one. The
   caller commits all affected faces together after checking capacity. */
static int impact_clip(struct impact_mesh *m,const struct impact_panel *p,
                       const hd_vertex *v,unsigned wedges,int emit){
    unsigned first=m->vertices;
    for(unsigned j=0;j<wedges;j++,v+=3){
        struct occlusion_point t[]={impact_xy(v),impact_xy(v+1),impact_xy(v+2)};
        double area=occlusion_area(t[0],t[1],t[2]);
        if(!area)return -1;
        for(unsigned i=1;i+1<p->corners;i++){
            struct occlusion_point face[]={p->p[0],p->p[i],p->p[i+1]},hit[8];
            double sign=occlusion_area(face[0],face[1],face[2]);
            if(!sign)return -1;
            unsigned n=occlusion_intersection(hit,t,face,sign>0?1:-1);
            if(!n)continue;
            if(!emit)return 1;
            if(m->vertices+3*(n-2)>m->max_vertices)return -1;
            /* Color follows the wedge. The mask follows this exact
               receiver triangle, including its affine UV interpolation. */
            const hd_vertex *src=m->vertex+impact_draw(m,p->position)->first+3*(i-1);
            for(unsigned k=2;k<n;k++){
                unsigned corners[]={0,k-1,k};
                for(unsigned l=0;l<3;l++){
                    struct occlusion_point pt=hit[corners[l]];
                    double weight=occlusion_area(t[1],t[2],pt)/area;
                    float a=(float)fmin(1,fmax(0,weight));
                    double b=occlusion_area(face[2],face[0],pt)/sign;
                    double c=occlusion_area(face[0],face[1],pt)/sign;
                    m->vertex[m->vertices++]=(hd_vertex){
                        .x=pt.x,.y=pt.y,.r=v->r*a,.g=v->g*a,.b=v->b*a,
                        .u=src[0].u+b*(src[1].u-src[0].u)+c*(src[2].u-src[0].u),
                        .v=src[0].v+b*(src[1].v-src[0].v)+c*(src[2].v-src[0].v)};
                }
            }
        }
    }
    return m->vertices>first;
}

static unsigned impact_joined_panels(struct impact_mesh *m,const struct fc_impact_pass *pass,
                                     const hd_vertex *fan,unsigned wedges,unsigned start,float scale,
                                     struct impact_panel anchor,struct impact_panel *late){
    struct impact_panel panel[IMPACT_MAX_PANELS],p={0};
    unsigned count=0;
    for(unsigned i=0;i<m->draws;i++){
        if(!impact_panel_at(m,pass,i,&p) || p.face->model!=anchor.face->model)continue;
        int overlap=impact_clip(m,&p,fan,wedges,0);
        if(overlap<0)return 0;
        if(!overlap)continue;
        if(count==IMPACT_MAX_PANELS)return 0;
        panel[count++]=p;
    }
    /* Grow the connected component through shared edges, in either order. */
    unsigned joined=0;
    for(unsigned i=0;i<count;i++)if(panel[i].position==anchor.position){
        panel[i]=panel[0];panel[0]=anchor;joined=1;break;
    }
    for(unsigned i=0;i<joined;i++)for(unsigned j=joined;j<count;j++){
        if(!impact_join(panel+i,panel+j,scale))continue;
        p=panel[j];panel[j]=panel[joined];panel[joined++]=p;
    }
    unsigned early=0;
    for(unsigned i=0;i<joined;i++)early+=panel[i].position<start;
    if(!early || early==joined)return 0;
    unsigned n=0;
    for(unsigned i=0;i<joined;i++)
        if(panel[i].position>start)late[n++]=panel[i];
    return n;
}

/* A piece can leave the center of the explosion while still inside the
   burst. Only its own flash may cover it. Leave any piece reaching in
   front of the burst's near extent under the original depth ordering. */
static int impact_fragment(const struct impact_panel *p,const struct fc_impact_flash *flash){
    if(!flash->attachment || p->face->attachment!=flash->attachment)return 0;
    for(unsigned i=0;i<p->corners;i++)
        if(p->face->depth[i]<=0 || p->face->depth[i]<flash->front)return 0;
    return 1;
}

static void impact_restore(struct impact_mesh *m,const struct fc_impact_pass *pass,
                           const struct fc_impact_flash *flash,float scale){
    unsigned start;
    const hd_vertex *fan=impact_fan(m,flash,&start);
    if(!fan)return;
    /* A large breakup must not crowd out the intact panels. */
    struct impact_panel anchor={0},p={0},late[2*IMPACT_MAX_PANELS];
    unsigned count=0;
    double key=DBL_MAX;
    for(unsigned i=0;i<m->draws;i++){
        if(!impact_panel_at(m,pass,i,&p))continue;
        if(p.face->attachment){
            if(count>IMPACT_MAX_PANELS || i<=start || !impact_fragment(&p,flash) ||
               impact_clip(m,&p,fan,flash->wedges,0)!=1)continue;
            if(count<IMPACT_MAX_PANELS)late[count]=p;
            count++;
        }else{
            double z=impact_key(&p,impact_xy(fan));
            if(z<key){key=z;anchor=p;}
        }
    }
    if(count>IMPACT_MAX_PANELS)count=0;
    if(anchor.face && flash->key<key)
        count+=impact_joined_panels(m,pass,fan,flash->wedges,start,scale,anchor,late+count);
    if(!count || m->draws+count>m->max_draws)return;
    struct impact_mesh pending=*m;
    unsigned after[2*IMPACT_MAX_PANELS];
    for(unsigned i=0;i<count;i++){
        unsigned begin=pending.vertices;
        if(impact_clip(&pending,late+i,fan,flash->wedges,1)!=1)return;
        after[i]=late[i].position+1;
        pending.draw[pending.draws++]=(hd_draw){.first=begin,.count=pending.vertices-begin,
            .tex=impact_draw(m,late[i].position)->tex,
            .shade=HD_MASKED_ADD,.blend=HD_ADD,.alpha=1,.polygon=1};
    }
    for(unsigned i=m->draws;i<pending.draws;i++){
        unsigned at=after[i-m->draws];
        for(unsigned j=m->draws;j<i;j++)if(after[j-m->draws]<=after[i-m->draws])at++;
        memmove(m->order+at+1,m->order+at,(i-at)*sizeof *m->order);
        m->order[at]=(uint16_t)i;
    }
    *m=pending;
}

static void impact_overlays(struct impact_mesh *m,const struct fc_impact_pass *pass,float scale){
    if(!pass || !pass->base || pass->count>FC_IMPACT_FLASHES || !(scale>0))return;
    for(unsigned i=0;i<pass->count;i++)impact_restore(m,pass,&pass->flash[i],scale);
}
#endif
