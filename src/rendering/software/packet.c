/* Screen commands use whole pixels. Lines and polygon vertices start in
   quarter pixels and are projected in place before material selection. */
#include "packet.h"
#include "native_drawpacket.h"
#include "native_spansvc.h"

int32_t fc_packet_scale(int16_t value,unsigned mode) {
    uint32_t v=(uint32_t)(int32_t)value;
    switch (mode) {
    case 0: return (int32_t)fc_dp_asr(v,1);
    case 1: return (int32_t)fc_dp_asr(v+fc_dp_asr(v,2),1);
    case 2: return (int32_t)(v-fc_dp_asr(v,2));
    case 3: return 4*value/5;
    case 5: return (int32_t)(v+fc_dp_asr(v,2));
    case 6: return (int32_t)(v+fc_dp_asr(v,1));
    case 7: return 8*value/5;
    case 8: return (int32_t)(2*v-fc_dp_asr(v,2));
    case 9: return 2*value;
    default: return value;
    }
}

static int32_t sprite_size(uint8_t n,unsigned mode) {
    switch (mode) {
    case 1: return (2*n+n/2)/2;
    case 2: return n+n/2;
    case 3: return 8*n/5;
    case 4: return 2*n;
    case 5: return 2*n+n/2;
    case 6: return 3*n;
    case 7: return 16*n/5;
    case 8: return 3*n+n/2;
    case 9: return 4*n;
    default: return n;
    }
}

static void expand_sprite(FcDrawPacket *p,unsigned mode,int32_t height,FcPacketBounds *bounds) {
    uint8_t u=p->uv[0].u,v=p->uv[0].v,w=p->uv[1].u,h=p->uv[1].v;
    int32_t x=p->xy[0].x,y=p->xy[0].y,width=w,rows=h;
    if ((p->style&7)==5) {
        x=fc_packet_scale(p->xy[0].x,mode);
        y=fc_packet_scale(p->xy[0].y,mode);
        width=sprite_size(w,mode);
        rows=sprite_size(h,mode);
    }
    /* UV endpoints wrap at the original size, independent of screen scale. */
    p->uv[1].u=p->uv[2].u=(uint8_t)(u+w);
    p->uv[1].v=v;
    p->uv[2].v=p->uv[3].v=(uint8_t)(v+h);
    p->uv[3].u=u;
    p->xy[0].x=p->xy[3].x=(int16_t)x;
    p->xy[1].x=p->xy[2].x=(int16_t)(x+width);
    p->xy[0].y=p->xy[1].y=(int16_t)y;
    p->xy[2].y=p->xy[3].y=(int16_t)(y+rows);
    *bounds=(FcPacketBounds){0,4,y,y+rows>height?height:y+rows};
}

static int32_t project(int32_t v,FcDpProjection projection) {
    return (int32_t)fc_dp_project((uint32_t)v,projection);
}

static int prepare_vertices(FcDrawPacket *p,unsigned count,unsigned mode,FcPacketBounds *out) {
    int32_t left=p->xy[0].x,right=left,top=p->xy[0].y,bottom=top;
    unsigned first=0;
    for (unsigned i=1;i<count;i++) {
        int32_t x=p->xy[i].x,y=p->xy[i].y;
        if (x<left) left=x;
        if (x>right) right=x;
        if (y<top) {
            top=y;
            first=i;
        }
        if (y>bottom) bottom=y;
    }
    enum { RIGHT=640*4, BOTTOM=480*4, EXTENT_LIMIT=3999 };
    if (bottom<0 || top>=BOTTOM || right<0 || left>=RIGHT) return 0;
    if (count>2) {
        if (top>=bottom || left>=right) return 0;
        if (bottom>BOTTOM) bottom=BOTTOM;
        if (bottom-top>=EXTENT_LIMIT || right-left>=EXTENT_LIMIT) return 0;
    }
    if (mode<=9) {
        FcDpProjection projection=fc_dp_projection(mode);
        top=project(top,projection);
        bottom=project(bottom,projection);
        /* Reject lines too if either edge collapses. Rejected packets
           retain their original coordinates and palette. */
        if (count>=2 && (top>=bottom || project(left,projection)>=project(right,projection)))
            return 0;
        for (unsigned i=0;i<count;i++) {
            p->xy[i].x=(int16_t)project(p->xy[i].x,projection);
            p->xy[i].y=(int16_t)project(p->xy[i].y,projection);
        }
    }
    *out=(FcPacketBounds){first,count,top,bottom};
    return 1;
}

static uint8_t luma(const FcDrawPacket *p,unsigned i) {
    return (uint8_t)fc_dp_luma(p->color[i].red,p->color[i].green,p->color[i].blue);
}

int fc_packet_prepare(FcDrawPacket *p,unsigned mode,int desaturate,int32_t height,
                      FcPacketBounds *bounds) {
    unsigned kind=p->style&7,level=p->style&0x70;
    *bounds=(FcPacketBounds){0};
    if (kind && kind<=4 && !prepare_vertices(p,kind,mode,bounds)) return 0;
    if (level==0x20) p->palette+=(p->color[0].level>>2)*512u;
    if (fc_dp_textured(p->style)) {
        if (kind==5 || kind==6) expand_sprite(p,mode,height,bounds);
        else if (desaturate && kind<5) {
            if (level==0x30) {
                p->color[0].level=luma(p,0);
                p->style=(uint8_t)((p->style&0xaf)|0x20);
                p->palette+=((p->color[0].level>>2)-32u)*512u;
            } else if (level==0x50) {
                for (unsigned i=0;i<4;i++) p->color[i].level=luma(p,i);
                p->style=(uint8_t)((p->style&0xcf)|0x40);
                p->palette-=16384;
            }
        }
    }
    return 1;
}

static uint8_t *pixel(const FcRasterTarget *t,int32_t x,int32_t y) {
    return t->pixels+(ptrdiff_t)y*t->pitch+2*x;
}

enum Blend { SOLID, HALF, ADD, SUBTRACT };

static void plot(uint8_t *dst,uint32_t color,enum Blend blend,int wide) {
    if (blend!=SOLID) {
        uint32_t bg=dst[0]|((uint32_t)dst[1]<<8);
        if (blend==HALF) color=fc_span_mix(bg,color,wide);
        else color=fc_span_change(bg,fc_span_unpack(color,wide),blend==SUBTRACT,wide);
    }
    dst[0]=(uint8_t)color;
    dst[1]=(uint8_t)(color>>8);
}

static void draw_box(const FcRasterTarget *t,const FcDrawPacket *p,unsigned mode,
                     uint32_t color,int wide) {
    int32_t x=fc_packet_scale(p->xy[0].x,mode),y=fc_packet_scale(p->xy[0].y,mode);
    int32_t w=fc_packet_scale(p->xy[1].x,mode),h=fc_packet_scale(p->xy[1].y,mode);
    if (!mode && p->xy[1].x==1) w=1;
    if (!mode && p->xy[1].y==1) h=1;
    int32_t right=x+w,bottom=y+h;
    if (x<0) x=0;
    if (y<0) y=0;
    if (right>t->width) right=t->width;
    if (bottom>t->height) bottom=t->height;
    if (x>=right || y>=bottom) return;
    enum Blend blend=!(p->style&8)?SOLID:p->blend==2?ADD:HALF;
    uint8_t *start=pixel(t,x,y);
    for (int32_t row=0;row<bottom-y;row++) {
        uint8_t *dst=start+(size_t)row*(t->pitch&~1u);
        for (int32_t i=0;i<right-x;i++) plot(dst+2*i,color,blend,wide);
    }
}

/* Producers clip the endpoints before submission. Never read past the
   table if a longer segment arrives. */
static uint32_t line_inverse(const uint32_t *inverse,unsigned length) {
    return length<FC_LINE_RECIPROCALS?inverse[length]:0x40000000u/length;
}

/* Lines sample the first endpoint and stop before the last. The +1
   offsets in the reciprocal and numerator are part of the PC rounding. */
static void draw_line(const FcRasterTarget *t,const FcDrawPacket *p,const FcPacketBounds *b,
                      uint32_t color,enum Blend blend,int wide,const uint32_t *inverse) {
    int32_t x=p->xy[b->first].x,last=p->xy[b->first^1].x,y=b->top;
    int32_t sign=x<last?1:-1;
    int32_t length=(last-x)*sign,height=b->bottom-y;
    if (length<=height) {
        uint32_t factor=line_inverse(inverse,(unsigned)height+1);
        uint32_t step=fc_span_slope((uint32_t)(last-x+1),factor),cursor=(uint32_t)x<<16;
        do {
            plot(pixel(t,(int32_t)fc_asr32(cursor,16),y),color,blend,wide);
            cursor+=step;
        } while (++y<b->bottom);
    } else {
        uint32_t factor=line_inverse(inverse,(unsigned)length+1);
        uint32_t step=fc_span_slope((uint32_t)(height+1),factor),cursor=(uint32_t)y<<16;
        for (;x!=last;x+=sign) {
            plot(pixel(t,x,y),color,blend,wide);
            cursor+=step;
            int32_t target=(int32_t)fc_asr32(cursor,16);
            if (target!=y) y+=target>y?1:-1;
        }
    }
}

void fc_packet_primitive(const FcRasterTarget *target,const FcDrawPacket *p,
                         const FcPacketBounds *bounds,unsigned mode,int wide,
                         const uint32_t *inverse) {
    uint32_t color=fc_span_pack(fc_span_rgb(fc_dp_shade(p->color[0].red),
                                          fc_dp_shade(p->color[0].green),
                                          fc_dp_shade(p->color[0].blue)),wide);
    int mix=(p->style&8) && p->blend==2;
    switch (p->style&7) {
    case 1: {
        /* Only these selectors defined a point size. The player runs
           the software viewport at mode 4, including for HD output. */
        static const uint8_t sizes[]={1,0,2,0,2,3,3,0,4,4};
        int size=mode<sizeof sizes?sizes[mode]:0;
        for (int y=0;y<size;y++)
            for (int x=0;x<size;x++)
                plot(pixel(target,p->xy[0].x+x,p->xy[0].y+y),color,mix?SUBTRACT:SOLID,wide);
        break;
    }
    case 2: draw_line(target,p,bounds,color,mix?ADD:SOLID,wide,inverse); break;
    case 5: case 6: draw_box(target,p,mode,color,wide); break;
    }
}
