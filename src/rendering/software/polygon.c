/* Packet polygons use signed 16.16 X and wrapping 10.22 texture
   coordinates. Each row samples the two edges before advancing them. */
#include "polygon.h"
#include "native_spansvc.h"
#include <stddef.h>

typedef struct {
    unsigned end;
    uint32_t x,u,v,dx,du,dv;
    FcSpanRgb light,step;
} Edge;

/* Packet setup fills its reciprocal table with this integer quotient. */
static uint32_t reciprocal(int32_t extent) {
    return 0x40000000u/(uint32_t)extent;
}

static uint32_t pixel(const uint8_t *p) {
    return p[0]|((uint32_t)p[1]<<8);
}

static void store_pixel(uint8_t *p,uint32_t color) {
    p[0]=(uint8_t)color;
    p[1]=(uint8_t)(color>>8);
}

static void nibbles(const FcPolygon *face,uint8_t *dst,uint32_t count,
                    uint32_t u,uint32_t v,uint32_t du,uint32_t dv) {
    int mixed=face->style&8;
    const FcPolygonVertex *a=face->vertices;
    FcSpanRgb factors=fc_span_rgb(a->red>>2,a->green>>2,a->blue>>2);
    /* The opaque four-bit path advances its destination before the
       first write. The blended paths start at the span's left pixel. */
    if (!mixed) dst+=2;
    for (uint32_t i=0;i<count;i++,u+=du,v+=dv) {
        uint32_t octet=face->target.texture[fc_span_nibble_addr(u,v)];
        uint32_t index=fc_span_index(octet,u);
        if (!index) continue;
        uint8_t *p=dst+2*i;
        uint32_t color=pixel(face->target.palette+2*index);
        if (mixed && face->blend!=1) {
            FcSpanRgb gain=fc_span_scale(fc_span_unpack(color,1),factors,5);
            color=fc_span_change(pixel(p),gain,face->blend!=2,1);
        } else if (mixed && (color&32)) color=fc_span_mix(color,pixel(p),1);
        store_pixel(p,color);
    }
}

static void byte_span(const FcPolygon *face,uint8_t *dst,uint32_t count,int lit,
                  uint32_t u,uint32_t v,uint32_t du,uint32_t dv) {
    uint32_t mask=lit?(face->style&8)<<2:32;
    const FcPolygonVertex *a=face->vertices;
    FcSpanRgb factors=fc_span_rgb(a->red,a->green,a->blue);
    for (uint32_t i=0;i<count;i++,u+=du,v+=dv) {
        uint32_t index=face->target.texture[fc_span_uv(u,v,lit)];
        if (!index) continue;
        uint8_t *p=dst+2*i;
        uint32_t color=pixel(face->target.palette+2*index);
        uint32_t value=color;
        if (lit) {
            FcSpanRgb gain=fc_span_scale(fc_span_unpack(color,1),factors,7);
            value=fc_span_pack(fc_span_limit(gain),1);
        }
        if (color&mask) value=fc_span_mix(value,pixel(p),1);
        store_pixel(p,value);
    }
}

static FcSpanRgb step_rgb(FcSpanRgb from,FcSpanRgb to,uint32_t inv) {
    return fc_span_rgb(fc_span_weight(to.r-from.r,inv),fc_span_weight(to.g-from.g,inv),
                       fc_span_weight(to.b-from.b,inv));
}

static FcSpanRgb advance_rgb(FcSpanRgb from,FcSpanRgb step,uint32_t n) {
    return fc_span_rgb(from.r+n*step.r,from.g+n*step.g,from.b+n*step.b);
}

static FcSpanRgb light(const FcPolygonVertex *v) {
    return fc_span_rgb((uint32_t)v->red<<20,(uint32_t)v->green<<20,(uint32_t)v->blue<<20);
}

static void solid_span(const FcPolygon *face,enum FcDpDraw draw,uint8_t *dst,uint32_t count) {
    const FcPolygonVertex *v=face->vertices;
    FcSpanRgb gain=fc_span_limit(fc_span_rgb(v->red>>2,v->green>>2,v->blue>>2));
    uint32_t color=fc_span_pack(gain,face->wide);
    for (uint32_t i=0;i<count;i++,dst+=2) {
        uint32_t value=color;
        if (draw==FC_DP_POLY_TINT) value=fc_span_change(pixel(dst),gain,face->blend!=2,face->wide);
        else if (face->style&8) value=fc_span_mix(color,pixel(dst),face->wide);
        store_pixel(dst,value);
    }
}

/* Interpolate the original byte levels in 12.20 fixed point. The
   untextured shade wraps at five bits. Textures use a six-bit gain. */
static void gradient_span(const FcPolygon *face,enum FcDpDraw draw,uint8_t *dst,uint32_t count,
                          FcSpanRgb rgb,FcSpanRgb step,uint32_t u,uint32_t v,uint32_t du,uint32_t dv) {
    for (uint32_t i=0;i<count;i++,dst+=2,u+=du,v+=dv,rgb=fc_span_sum(rgb,step)) {
        if (draw==FC_DP_POLY_SHADE) {
            FcSpanRgb pen=fc_span_rgb((rgb.r>>22)&31,(rgb.g>>22)&31,(rgb.b>>22)&31);
            uint32_t color=fc_span_pack(pen,face->wide);
            if (face->style&8) color=fc_span_mix(color,pixel(dst),face->wide);
            store_pixel(dst,color);
        } else {
            uint32_t index=face->target.texture[fc_span_uv(u,v,0)];
            if (!index) continue;
            uint32_t color=pixel(face->target.palette+2*index);
            FcSpanRgb gain=fc_span_rgb((rgb.r>>22)&63,(rgb.g>>22)&63,(rgb.b>>22)&63);
            FcSpanRgb delta=fc_span_scale(fc_span_unpack(color,face->wide),gain,5);
            store_pixel(dst,fc_span_change(pixel(dst),delta,face->blend!=2,face->wide));
        }
    }
}

static void span(const FcPolygon *face,enum FcDpDraw draw,uint8_t *row,
                 const Edge *left,const Edge *right) {
    if ((int32_t)left->x>(int32_t)right->x) {
        const Edge *swap=right;
        right=left;
        left=swap;
    }
    int32_t x=(int32_t)fc_asr32(left->x,16);
    int32_t end=(int32_t)fc_asr32(right->x,16);
    if (x>=face->width || end<=0 || x>=end) return;
    /* The full span determines both increments. Apply clipping afterwards. */
    uint32_t inv=reciprocal(end-x);
    uint32_t du=fc_span_weight(right->u-left->u,inv);
    uint32_t dv=fc_span_weight(right->v-left->v,inv);
    uint32_t u=left->u,v=left->v;
    if (x<0) {
        u+=(uint32_t)-x*du;
        v+=(uint32_t)-x*dv;
        x=0;
    }
    if (end>face->width) end=face->width;
    uint8_t *dst=row+2*x;
    uint32_t count=(uint32_t)(end-x);
    if (draw==FC_DP_POLY_FLAT || draw==FC_DP_POLY_TINT) {
        solid_span(face,draw,dst,count);
    } else if (draw==FC_DP_POLY_TEXTURE || draw==FC_DP_POLY_SHADE) {
        FcSpanRgb step=step_rgb(left->light,right->light,inv);
        int32_t offset=x-(int32_t)fc_asr32(left->x,16);
        FcSpanRgb start=advance_rgb(left->light,step,(uint32_t)offset);
        gradient_span(face,draw,dst,count,start,step,u,v,du,dv);
    } else if (draw==FC_DP_SPAN_NIBBLES) nibbles(face,dst,count,u,v,du,dv);
    else byte_span(face,dst,count,draw==FC_DP_SPAN_MODULATE,u,v,du,dv);
}

static int edge(const FcPolygon *face,Edge *e,int32_t y,int forward) {
    const FcPolygonVertex *v=face->vertices+e->end;
    if (v->y>y) return 1;
    for (unsigned i=0;i<face->count;i++) {
        unsigned next=forward?e->end+1:e->end+face->count-1;
        if (next>=face->count) next-=face->count;
        const FcPolygonVertex *w=face->vertices+next;
        e->end=next;
        int32_t height=w->y-v->y;
        if (height>0) {
            uint32_t inv=reciprocal(height);
            e->light=light(v);
            e->step=step_rgb(e->light,light(w),inv);
            e->x=(uint32_t)v->x<<16;
            e->u=(uint32_t)v->u<<22;
            e->v=(uint32_t)v->v<<22;
            e->dx=fc_span_weight(((uint32_t)w->x<<16)-e->x,inv);
            e->du=fc_span_weight(((uint32_t)w->u<<22)-e->u,inv);
            e->dv=fc_span_weight(((uint32_t)w->v<<22)-e->v,inv);
            return 1;
        }
        v=w;
    }
    return 0;
}

static void advance(Edge *e,uint32_t n) {
    e->light=advance_rgb(e->light,e->step,n);
    e->x+=n*e->dx;
    e->u+=n*e->du;
    e->v+=n*e->dv;
}

static void scan_polygon(const FcPolygon *face,enum FcDpDraw draw) {
    if (face->count<3 || face->count>4 || face->first>=face->count || face->width<=0) return;
    Edge left={.end=face->first},right=left;
    int32_t y=face->top;
    uint8_t *row=face->target.pixels;
    if (y>0) row+=(size_t)y*face->target.pitch;
    while (y<face->bottom) {
        if (!edge(face,&left,y,0) || !edge(face,&right,y,1)) return;
        int32_t stop=face->vertices[left.end].y;
        if (face->vertices[right.end].y<stop) stop=face->vertices[right.end].y;
        if (face->bottom<stop) stop=face->bottom;
        if (stop<=y) return;
        if (y<0) {
            int32_t skip=(stop<0?stop:0)-y;
            advance(&left,(uint32_t)skip);
            advance(&right,(uint32_t)skip);
            /* The lit-texture route advances only the second edge's
               X twice at the top clip. Its UV and levels advance once. */
            if (draw==FC_DP_POLY_TEXTURE) right.x+=(uint32_t)skip*right.dx;
            y+=skip;
        }
        for (;y<stop;y++) {
            span(face,draw,row,&left,&right);
            advance(&left,1);
            advance(&right,1);
            if (y+1<face->bottom) row+=face->target.pitch;
        }
    }
}

static int reverse_winding(const FcPolygon *face) {
    const FcPolygonVertex *v=face->vertices;
    uint32_t area=fc_dp_orientation(v[0].x,v[0].y,v[1].x,v[1].y,v[2].x,v[2].y,0);
    /* A ramp wall can end in a point. Use the other triangle only for
       an opaque fixed-palette quad with coincident first corners and UV.
       A signed zero elsewhere still selects the original winding. */
    if (face->count==4 && v[0].x==v[1].x && v[0].y==v[1].y &&
        (v[1].x!=v[2].x || v[1].y!=v[2].y) &&
        v[0].u==v[1].u && v[0].v==v[1].v && (face->style&7)==4) {
        FcDpMaterial m=fc_dp_material(face->style,face->format);
        if (m.bank_mode==FC_DP_FIXED_BANK && m.blend==FC_DP_NO_BLEND) {
            uint32_t other=fc_dp_orientation(v[0].x,v[0].y,v[2].x,v[2].y,v[3].x,v[3].y,0);
            if (other&0x7fffffffu) area=other;
        }
    }
    return area>>31;
}

static void raster_polygon(const FcPolygon *face,FcDpRoute route) {
    FcRasterVertex vertices[4];
    int reverse=reverse_winding(face);
    for (unsigned i=0;i<face->count;i++) {
        const FcPolygonVertex *v=face->vertices+(reverse?face->count-i-1:i);
        vertices[i]=(FcRasterVertex){
            v->x,v->y,(uint16_t)fc_dp_lit_channel(v->level),(uint16_t)fc_dp_lit_channel(v->red),
            (uint16_t)fc_dp_lit_channel(v->green),(uint16_t)fc_dp_lit_channel(v->blue),
            v->u*face->uv_scale,v->v*face->uv_scale
        };
    }
    if (route.draw==FC_DP_RASTER_TINT) {
        vertices[0].red=(uint16_t)fc_dp_shade(face->vertices[0].red);
        vertices[0].green=(uint16_t)fc_dp_shade(face->vertices[0].green);
        vertices[0].blue=(uint16_t)fc_dp_shade(face->vertices[0].blue);
    }
    fc_raster_polygon(&face->target,(enum FcRasterMode)route.mode,vertices,face->count);
}

static void material(const FcPolygon *face) {
    FcDpRoute route=fc_dp_route(fc_dp_material(face->style,face->format),face->blend);
    if (route.draw==FC_DP_SKIP) return;
    if (route.draw>=FC_DP_RASTER_COLOUR) raster_polygon(face,route);
    else scan_polygon(face,route.draw);
}

static void split_triangle(const FcPolygon *quad,unsigned replace) {
    FcPolygon tri=*quad;
    tri.count=3;
    /* Draw corners 0/1/3 and 3/1/2 without moving the color slots. */
    tri.vertices[replace].x=quad->vertices[3].x;
    tri.vertices[replace].y=quad->vertices[3].y;
    tri.vertices[replace].u=quad->vertices[3].u;
    tri.vertices[replace].v=quad->vertices[3].v;
    tri.first=0;
    tri.top=tri.bottom=tri.vertices[0].y;
    int32_t left=tri.vertices[0].x,right=left;
    for (unsigned i=1;i<3;i++) {
        const FcPolygonVertex *v=tri.vertices+i;
        if (v->x<left) left=v->x;
        if (v->x>right) right=v->x;
        if (v->y<tri.top) {
            tri.top=v->y;
            tri.first=i;
        }
        if (v->y>tri.bottom) tri.bottom=v->y;
    }
    if (tri.bottom<0 || tri.top>=tri.bottom || right<0 || right<=left ||
        left>=tri.width || tri.top>=tri.height) return;
    if (tri.bottom>tri.height) tri.bottom=tri.height;
    material(&tri);
}

void fc_draw_polygon(const FcPolygon *face) {
    if (face->count<3 || face->count>4 || face->first>=face->count || face->top>=face->height)
        return;
    if (face->count==4) {
        const FcPolygonVertex *v=face->vertices;
        unsigned top=face->first;
        int32_t opposite=v[(top+2)&3].y;
        if (opposite<v[(top+1)&3].y && opposite<v[(top+3)&3].y) {
            split_triangle(face,2);
            split_triangle(face,0);
            return;
        }
    }
    if (face->bottom>face->height) {
        FcPolygon clipped=*face;
        clipped.bottom=clipped.height;
        material(&clipped);
    } else material(face);
}
