/* Software polygon drawing. Each triangle has two edge lists, either of
   which may start a new segment on the middle vertex's row. Keep the
   interpolants local so adjacent faces can use different materials. */
#include "raster.h"
#include "native_rastersvc.h"
#include <stddef.h>
#include <string.h>

enum { U,V,LEVEL,RED,GREEN,BLUE,LANES };
typedef struct {
    uint32_t value[LANES];
} Attributes;

typedef struct {
    double x;
    float slope;
    int32_t rows;
    Attributes start,step;
} Edge;

typedef struct {
    const FcRasterTarget *target;
    enum FcRasterMode mode;
    Attributes dx;
    const uint8_t *red,*green,*blue;
} Material;

static uint32_t nearest(double value) {
    return fc_raster_integer(value,0);
}

static uint32_t read_pixel(const uint8_t *p) {
    return p[0]|((uint32_t)p[1]<<8);
}

static void write_pixel(uint8_t *p,uint32_t value) {
    p[0]=(uint8_t)value;
    p[1]=(uint8_t)(value>>8);
}

static void flat_span(const Material *m,uint8_t *pixels,uint32_t count,const Attributes *a) {
    uint32_t gb=fc_raster_pair(a->value[BLUE],a->value[GREEN]);
    uint32_t red=a->value[RED]<<16;
    uint32_t gb_step=fc_raster_pair(m->dx.value[BLUE],m->dx.value[GREEN]);
    uint32_t red_step=m->dx.value[RED]<<16;
    if (m->mode==FC_RASTER_ADD) {
        fc_raster_add_rgb565(pixels,count,gb,red,gb_step,red_step);
        return;
    }
    for (uint32_t i=0;i<count;i++,pixels+=2) {
        FcRasterChannels gain={(gb>>10)&63u,gb>>26,red>>26};
        write_pixel(pixels,fc_raster_combine(read_pixel(pixels),gain,1,1));
        gb+=gb_step;
        red+=red_step;
    }
}

/* The plain texture path advances U and V as independent 16.16 lanes.
   Each wraps at 256 texels. Other textured modes advance a packed pair
   of 8.8 coordinates, where U can carry into V. */
static inline void texture_span(const Material *m,uint8_t *pixels,uint32_t count,
                                const Attributes *a,unsigned rows) {
    const FcRasterTarget *t=m->target;
    uint32_t u=a->value[U],v=a->value[V];
    for (uint32_t i=0;i<count;i++,pixels+=2) {
        /* Sloping video quads can pass either edge by a fraction of a
           texel. Clamp before wrapping the unsigned 16.16 coordinate. */
        uint32_t row=(v>>16)&255u;
        if (rows) {
            if ((int32_t)v<0) row=0;
            else if ((v>>16)>=rows) row=rows-1;
        }
        uint32_t index=(row<<8)|((u>>16)&255u);
        uint32_t texel=t->texture[index];
        if (texel) write_pixel(pixels,read_pixel(t->palette+2*texel));
        u+=m->dx.value[U];
        v+=m->dx.value[V];
    }
}

/* Marker blending uses all six green bits. A palette index of zero
   skips the pixel entirely, even when the light selects a higher bank. */
static void indexed_span(const Material *m,uint8_t *pixels,uint32_t count,const Attributes *a) {
    const FcRasterTarget *t=m->target;
    uint32_t uv=fc_raster_uv(a->value[U],a->value[V]);
    uint32_t step=fc_raster_uv(m->dx.value[U],m->dx.value[V]);
    int banked=m->mode>=FC_RASTER_BANK;
    int mixed=m->mode==FC_RASTER_MARKER || m->mode==FC_RASTER_BANK_MARKER;
    int blend=m->mode!=FC_RASTER_BANK && !mixed;
    int subtract=m->mode==FC_RASTER_TEXTURE_SUBTRACT || m->mode==FC_RASTER_TINT_SUBTRACT ||
                 m->mode==FC_RASTER_BANK_SUBTRACT;
    uint32_t light=banked?a->value[LEVEL]:0;
    uint32_t phase=light<<22,bank=(light>>10)&63u;
    uint32_t delta=banked?m->dx.value[LEVEL]:0;
    for (uint32_t i=0;i<count;i++,pixels+=2,uv+=step) {
        uint32_t texel=t->texture[fc_raster_index(uv)];
        FcRasterShade next=fc_raster_shade(phase,bank,delta<<22,(delta>>10)&255u);
        if (texel) {
            /* Add and subtract sample the advanced bank. The plain and
               marker paths use the bank from the start of this pixel. */
            uint32_t index=((blend?next.bank:bank)<<8)|texel;
            uint32_t source=read_pixel(t->palette+2*index);
            if (blend) {
                FcRasterChannels gain=fc_raster_split(source,1);
                if (m->red) {
                    gain.blue=m->blue[gain.blue];
                    gain.green=m->green[gain.green];
                    gain.red=m->red[gain.red];
                }
                source=fc_raster_combine(read_pixel(pixels),gain,1,subtract);
            } else if (mixed && fc_raster_mixed(source,1)) {
                source=fc_raster_half(source,read_pixel(pixels),1);
            }
            write_pixel(pixels,source);
        }
        phase=next.fraction;
        bank=next.bank;
    }
}

/* Green shares the high half of the red accumulator. Preserve the carry
   between those halves. The blue increment occupies a separate high word. */
static void lit_span(const Material *m,uint8_t *pixels,uint32_t count,const Attributes *a) {
    const FcRasterTarget *t=m->target;
    uint32_t uv=fc_raster_uv(a->value[U],a->value[V]);
    uint32_t step=fc_raster_uv(m->dx.value[U],m->dx.value[V]);
    uint32_t rg=fc_raster_pair(a->value[RED],a->value[GREEN]);
    uint32_t rg_step=fc_raster_pair(m->dx.value[RED],m->dx.value[GREEN]);
    uint32_t blue=a->value[BLUE]<<16,blue_step=m->dx.value[BLUE]<<16;
    for (uint32_t i=0;i<count;i++,pixels+=2) {
        uint32_t texel=t->texture[fc_raster_index(uv)];
        if (texel) {
            FcRasterChannels gain=fc_raster_split(read_pixel(t->palette+2*texel),1);
            gain.blue=t->multiply[32*(blue>>26)+gain.blue];
            gain.green=t->multiply[32*(rg>>26)+gain.green];
            gain.red=t->multiply[32*((rg>>10)&63u)+gain.red];
            uint32_t color;
            if (m->mode==FC_RASTER_LIT_ADD) {
                color=fc_raster_combine(read_pixel(pixels),gain,1,0);
            } else {
                gain.blue&=31;
                gain.green&=31;
                gain.red&=31;
                color=fc_raster_pack(gain,1);
            }
            write_pixel(pixels,color);
        }
        uv+=step;
        rg+=rg_step;
        blue+=blue_step;
    }
}

static void advance(Attributes *a,const Attributes *slope,double distance) {
    for (unsigned i=0;i<LANES;i++)
        a->value[i]+=nearest((int32_t)slope->value[i]*distance);
}

static void draw_row(const Material *m,uint8_t *pixels,const Edge *left,const Edge *right) {
    int32_t x=(int32_t)nearest(left->x),end=(int32_t)nearest(right->x);
    if (end>m->target->width) end=m->target->width;
    int clipped=x<0;
    if (clipped) x=0;
    if (x>=end) return;
    uint32_t count=(uint32_t)(end-x);
    pixels+=2u*(uint32_t)x;
    Attributes a=left->start;
    /* Plain textures always sample at left+1. Other modes apply this
       correction only when the left end of a span was clipped. */
    if (clipped || m->mode==FC_RASTER_TEXTURE) advance(&a,&m->dx,(double)x+1.0-left->x);
    switch (m->mode) {
    case FC_RASTER_ADD: case FC_RASTER_SUBTRACT:
        flat_span(m,pixels,count,&a);
        break;
    case FC_RASTER_TEXTURE:
        if (m->target->texture_rows) texture_span(m,pixels,count,&a,m->target->texture_rows);
        else texture_span(m,pixels,count,&a,0);
        break;
    case FC_RASTER_LIT: case FC_RASTER_LIT_ADD:
        lit_span(m,pixels,count,&a);
        break;
    case FC_RASTER_WHITE:
        memset(pixels,255,2u*count);
        break;
    default:
        indexed_span(m,pixels,count,&a);
        break;
    }
}

static void components(const FcRasterVertex *v,double *a) {
    a[U]=v->u;
    a[V]=v->v;
    a[LEVEL]=(int16_t)v->level;
    a[RED]=(int16_t)v->red;
    a[GREEN]=(int16_t)v->green;
    a[BLUE]=(int16_t)v->blue;
}

/* The reciprocal of twice the signed area is shared by all six lanes.
   Horizontal derivatives truncate toward zero. Edge starts, per-row
   derivatives and fractional clipping corrections round to nearest even. */
static Attributes derivatives(const FcRasterVertex *top,const FcRasterVertex *left,
                              const FcRasterVertex *right) {
    double l[LANES],r[LANES],origin[LANES];
    components(top,origin);
    components(left,l);
    components(right,r);
    double dy_left=(double)left->y-top->y,dy_right=(double)right->y-top->y;
    double area=((double)right->x-top->x)*dy_left-((double)left->x-top->x)*dy_right;
    double inverse=area==0?0:1.0/area;
    Attributes dx;
    for (unsigned i=0;i<LANES;i++) {
        double product=(r[i]-origin[i])*dy_left-(l[i]-origin[i])*dy_right;
        double scale=i<LEVEL?inverse:inverse*256.0;
        dx.value[i]=area==0?0x80000000u:fc_raster_integer(product*scale,0xc00);
    }
    return dx;
}

/* X slopes are stored as float before row stepping. Left edges multiply
   by a shared reciprocal. Right edges divide directly. Only the left
   edge carries texture coordinates and light levels. */
static Edge segment(const FcRasterVertex *start,const FcRasterVertex *end,int left) {
    Edge e={.x=start->x,.rows=end->y-start->y};
    double dx=(double)end->x-start->x;
    if (!left) {
        e.slope=(float)(dx/e.rows);
        return e;
    }
    double inverse=1.0/e.rows;
    e.slope=(float)(dx*inverse);
    double a[LANES],b[LANES];
    components(start,a);
    components(end,b);
    for (unsigned i=0;i<LANES;i++) {
        if (i<LEVEL) {
            e.start.value[i]=nearest(a[i]);
            e.step.value[i]=nearest((b[i]-a[i])*inverse);
        } else {
            /* The initial level uses all 16 bits. Rates use the low byte. */
            e.start.value[i]=(uint32_t)(uint16_t)(int32_t)a[i]<<8;
            int delta=(int)(uint8_t)(int32_t)b[i]-(int)(uint8_t)(int32_t)a[i];
            e.step.value[i]=nearest(delta*256.0*inverse);
        }
    }
    return e;
}

static unsigned edges(Edge *out,const FcRasterVertex *top,const FcRasterVertex *first,
                      const FcRasterVertex *second,int left) {
    unsigned n=0;
    if (top->y<first->y) out[n++]=segment(top,first,left);
    if (first->y<second->y) out[n++]=segment(first,second,left);
    return n;
}

static Edge *crop(Edge *edge,Edge *limit,int32_t skip,int left) {
    while (edge<limit && edge->rows<=skip) {
        skip-=edge->rows;
        ++edge;
    }
    if (edge<limit && skip) {
        edge->x+=skip*(double)edge->slope;
        edge->rows-=skip;
        if (left) advance(&edge->start,&edge->step,skip);
    }
    return edge;
}

static void triangle(Material *m,const FcRasterVertex *a,const FcRasterVertex *b,
                     const FcRasterVertex *c) {
    const FcRasterVertex *v[]={a,b,c};
    unsigned first=b->y<a->y;
    if (c->y<v[first]->y) first=2;
    const FcRasterVertex *top=v[first],*l=v[(first+1)%3],*r=v[(first+2)%3];
    int32_t y=top->y;
    const FcRasterTarget *t=m->target;
    if (y>=t->height || (y==l->y && y==r->y)) return;
    Edge lhs[2],rhs[2];
    Edge *left_end=lhs+edges(lhs,top,l,r,1),*right_end=rhs+edges(rhs,top,r,l,0);
    int32_t skip=y<0?-y:0;
    Edge *left=crop(lhs,left_end,skip,1),*right=crop(rhs,right_end,skip,0);
    y+=skip;
    m->dx=derivatives(top,l,r);
    while (y<t->height && left<left_end && right<right_end) {
        draw_row(m,t->pixels+(size_t)y*t->pitch,left,right);
        ++y;
        if (!--left->rows) ++left;
        else {
            left->x+=left->slope;
            for (unsigned i=0;i<LANES;i++) left->start.value[i]+=left->step.value[i];
        }
        if (!--right->rows) ++right;
        else right->x+=right->slope;
    }
}

void fc_raster_polygon(const FcRasterTarget *target,enum FcRasterMode mode,
                       const FcRasterVertex *vertices,unsigned count) {
    if (count<3 || mode>FC_RASTER_WHITE) return;
    int32_t min_x=vertices[0].x,max_x=min_x,min_y=vertices[0].y,max_y=min_y;
    for (unsigned i=1;i<count;i++) {
        if (vertices[i].x<min_x) min_x=vertices[i].x;
        if (vertices[i].x>max_x) max_x=vertices[i].x;
        if (vertices[i].y<min_y) min_y=vertices[i].y;
        if (vertices[i].y>max_y) max_y=vertices[i].y;
    }
    if (min_x==max_x || min_y==max_y || max_x<0 || max_y<0 ||
        min_x>target->width || min_y>target->height) return;
    Material m={.target=target,.mode=mode};
    if (mode==FC_RASTER_TINT_ADD || mode==FC_RASTER_TINT_SUBTRACT) {
        unsigned mask=mode==FC_RASTER_TINT_ADD?31u:63u;
        m.blue=target->multiply+32*(vertices[0].blue&mask);
        m.green=target->multiply+32*(vertices[0].green&mask);
        m.red=target->multiply+32*(vertices[0].red&mask);
    }
    for (unsigned i=2;i<count;i++)
        triangle(&m,vertices,vertices+i-1,vertices+i);
}
