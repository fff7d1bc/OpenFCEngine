/* Colour ramps on the polygon ring. XY coordinates use sixteen
   fractional bits. Light accumulators start at byte << 20. */
#include "rewrite_spansvc_frame.h"
#include "math/native_integer.h"

static inline uint32_t gradient_light(uint32_t packet,uint32_t i,unsigned k) {
    return span_byte(packet+4*i+25+k)<<20;
}
static inline uint32_t gradient_light_step(uint32_t packet,uint32_t i,unsigned k,
                                           uint32_t initial,uint32_t scale) {
    return fc_span_weight(gradient_light(packet,i,k)-initial,scale);
}

/* Local vector slots are interleaved. The order of the vertex fetches
   differs on the two sides. One-row edges reuse the prior slope words. */
static inline void shade_edge(uint32_t fp,unsigned right) {
    uint32_t i=right?g_edx:g_edi;
    uint32_t red=gradient_light(g_ecx,i,0);
    uint32_t x,green;
    if (right) {
        x=polygon_x(g_ecx,i);
        green=gradient_light(g_ecx,i,1);
    } else {
        green=gradient_light(g_ecx,i,1);
        x=polygon_x(g_ecx,i);
    }
    uint32_t blue=gradient_light(g_ecx,i,2);
    if (right) {
        MEM32(fp-12)=red;
        MEM32(fp-16)=green;
        MEM32(fp-28)=g_edi=x;
        MEM32(fp-32)=blue;
        g_ebx=MEM32(fp+12);
    } else {
        MEM32(fp+24)=red;
        MEM32(fp-8)=green;
        MEM32(fp-24)=g_edi=blue;
        MEM32(fp+12)=g_ebx=x;
        g_edx=blue>>20;
    }
    player_sub(g_eax,1);
    if ((int32_t)g_eax<=1) return;
    uint32_t scale=span_word(MEM32(fp-84)+4*g_eax);
    uint32_t step=fp-(right?68:52);
    MEM32(fp-36)=scale;
    MEM32(step)=fc_span_weight(polygon_x(g_ecx,g_esi)-x,scale);
    MEM32(step-4)=gradient_light_step(g_ecx,g_esi,0,red,scale);
    MEM32(step-8)=gradient_light_step(g_ecx,g_esi,1,green,scale);
    polygon_step(gradient_light(g_ecx,g_esi,2)-blue,scale);
    MEM32(step-12)=g_eax;
}
static inline void shade_step_edges(uint32_t fp,uint32_t n) {
    g_ebx+=MEM32(fp-52)*n;
    MEM32(fp+24)+=MEM32(fp-56)*n;
    MEM32(fp-8)+=MEM32(fp-60)*n;
    MEM32(fp-24)+=MEM32(fp-64)*n;
    g_edi+=MEM32(fp-68)*n;
    MEM32(fp-12)+=MEM32(fp-72)*n;
    g_edx=MEM32(fp-16)+MEM32(fp-76)*n;
    g_esi=MEM32(fp-32)+MEM32(fp-80)*n;
    MEM32(fp+12)=g_ebx;
    MEM32(fp-28)=g_edi;
    MEM32(fp-16)=g_edx;
    MEM32(fp-32)=g_esi;
}
static inline int shade_visible(uint32_t fp) {
    unsigned flipped=(int32_t)g_ebx>(int32_t)g_edi;
    uint32_t limit=MEM32(fp-92);
    if (flipped) g_esi=limit;
    else g_edx=limit;
    g_eax=fc_asr32(flipped?g_edi:g_ebx,16);
    MEM32(fp-36)=g_eax;
    player_sub(g_eax,limit);
    if ((int32_t)g_eax>=(int32_t)limit) return 0;
    g_eax=fc_asr32(flipped?g_ebx:g_edi,16);
    MEM32(fp-88)=g_eax;
    player_test(g_eax);
    if ((int32_t)g_eax<=0) return 0;
    if (flipped) {
        g_esi=MEM32(fp-12);
        g_edi=g_edx;
        g_ebx=MEM32(fp-32);
        g_eax=MEM32(fp+24);
        MEM32(fp-40)=MEM32(fp-8);
        g_edx=MEM32(fp-24);
    } else {
        g_esi=MEM32(fp+24);
        g_edi=MEM32(fp-8);
        g_ebx=MEM32(fp-24);
        g_eax=MEM32(fp-12);
        MEM32(fp-40)=MEM32(fp-16);
        g_edx=MEM32(fp-32);
    }
    return 1;
}
static inline int shade_interior(uint32_t fp) {
    MEM32(fp-44)=g_edx;
    uint32_t left=MEM32(fp-36),right=MEM32(fp-88);
    g_edx=right-left;
    MEM32(fp-48)=g_edx;
    player_test(g_edx);
    if ((int32_t)g_edx<=0) return 0;
    uint32_t scale=span_word(MEM32(fp-84)+4*g_edx);
    uint32_t width=polygon_min(right,MEM32(fp-92))-left;
    uint32_t red=fc_span_weight(g_eax-g_esi,scale);
    uint32_t green=fc_span_weight(MEM32(fp-40)-g_edi,scale);
    uint32_t blue_delta=MEM32(fp-44)-g_ebx;
    uint32_t blue=fc_span_weight(blue_delta,scale);
    MEM32(fp-100)=red;
    MEM32(fp-40)=green;
    MEM32(fp-44)=blue_delta;
    MEM32(fp-20)=blue;
    if ((int32_t)left<0) {
        width+=left;
        g_esi-=left*red;
        g_edi-=left*green;
        g_ebx-=left*blue;
        MEM32(fp-36)=left=0;
    }
    g_edx=left;
    g_ecx=MEM32(fp+28)+2*left;
    MEM32(fp-88)=g_ecx;
    MEM32(fp-48)=g_eax=width;
    player_test(width);
    if ((int32_t)width>0) return 1;
    g_ecx=MEM32(fp+8);
    return 0;
}
/* Shade uses five bits from each interpolated accumulator, wrapping
   overbright input. Unlike the flat path the separate green lane starts
   fifteen bits above the input green in both output formats. */
static inline int shade_pixel(uint32_t fp) {
    unsigned wide=span_byte(SPAN_WIDE)!=0;
    FcSpanRgb pen=fc_span_rgb((g_esi>>22)&31,(g_edi>>22)&31,(g_ebx>>22)&31);
    g_eax=fc_span_pack(pen,wide);
    g_edx=MEM8(fp-1);
    fc_frame_test8(g_edx,g_edx);
    if (!g_edx) return 0;
    uint32_t dst=span_half(g_ecx);
    uint32_t result=fc_span_mix(g_eax,dst,wide);
    if (wide) {
        g_eax=(dst&0xf81f)|((dst&0x07c0)<<15);
        g_edx=result&0xf81f;
        g_ecx=result&0x07c0;
    } else {
        g_eax=fc_span_separate(dst,0);
        g_edx=result&0x3e0;
        g_ecx=result&0x7c1f;
    }
    player_test(g_ecx);
    return 1;
}
static void shade_polygon(unsigned entry) {
    if (!entry) polygon_open(132);
    uint32_t fp=g_ebp,step;
    switch (entry) {
    case 1: goto next_edges;
    case 2: goto right_tip;
    case 3: goto retain_right;
    case 4: goto bounds;
    case 5: goto skip_top;
    case 6: goto row;
    case 7: goto interior;
    case 8: goto pixel;
    case 9: goto mix;
    case 10: goto emit;
    case 11: goto advance;
    case 12: goto left_end;
    default: break;
    }
    MEM32(fp-84)=span_word(SPAN_INV);
    MEM32(fp-104)=span_word(SPAN_PITCH);
    MEM32(fp-92)=span_word(SPAN_LIMIT);
    g_ecx=MEM32(fp+8);
    MEM8(fp-1)=(span_byte(g_ecx+4)>>3)&1;
    g_eax=MEM32(fp+12);
    MEM32(fp-112)=MEM32(fp-116)=g_eax;
    MEM32(fp-108)=MEM32(fp+24)-1;
    goto left_tip;
next_edges:
    SPAN_AT(0x40f403);
    g_eax=MEM32(fp-116);
left_tip:
    g_edx=polygon_y(g_ecx,g_eax);
    g_edi=g_eax;
    g_eax=MEM32(fp+16);
    player_sub(g_eax,g_edx);
    while ((int32_t)g_eax>=(int32_t)g_edx) {
        g_esi=(int32_t)(g_edi-1)<0?MEM32(fp-108):g_edi-1;
        g_ebx=polygon_y(g_ecx,g_esi);
        g_eax=g_ebx-g_edx;
        MEM32(fp-116)=g_esi;
        player_test(g_eax);
        if ((int32_t)g_eax>0) goto left_end;
        g_eax=MEM32(fp+16);
        g_edx=g_ebx;
        g_edi=g_esi;
        player_sub(g_eax,g_edx);
    }
    g_ebx=MEM32(fp+12);
    goto right_tip;
left_end:
    SPAN_AT(0x40f8ef);
    shade_edge(fp,0);
right_tip:
    SPAN_AT(0x40f440);
    g_edx=MEM32(fp-112);
    g_esi=MEM32(fp+16);
    g_eax=polygon_y(g_ecx,g_edx);
    MEM32(fp-20)=g_eax;
    player_sub(g_esi,g_eax);
    while ((int32_t)MEM32(fp+16)>=(int32_t)MEM32(fp-20)) {
        g_esi=g_edx+1;
        if ((int32_t)g_esi>(int32_t)MEM32(fp-108)) g_esi=0;
        g_edi=polygon_y(g_ecx,g_esi);
        g_eax=g_edi-MEM32(fp-20);
        MEM32(fp-112)=g_esi;
        if ((int32_t)g_eax>0) {
            shade_edge(fp,1);
            goto bounds;
        }
        g_eax=MEM32(fp+16);
        g_edx=g_esi;
        MEM32(fp-20)=g_edi;
        player_sub(g_eax,g_edi);
    }
retain_right:
    SPAN_AT(0x40f560);
    g_edi=MEM32(fp-28);
bounds:
    SPAN_AT(0x40f563);
    g_eax=polygon_y(g_ecx,MEM32(fp-116));
    g_eax=polygon_min(g_eax,polygon_y(g_ecx,MEM32(fp-112)));
    MEM32(fp-20)=g_eax;
    g_edx=MEM32(fp+16);
    if ((int32_t)g_edx>=0) goto band;
    polygon_skip_top(g_edx,g_eax);
skip_top:
    SPAN_AT(0x40f592);
    MEM32(fp+16)=g_edx+g_eax;
    shade_step_edges(fp,g_eax);
    g_eax=MEM32(fp-20);
band:
    g_esi=MEM32(fp+20);
    g_eax=polygon_min(g_eax,g_esi);
    g_edx=MEM32(fp+16);
    if ((int32_t)g_edx>=(int32_t)g_eax) goto check_bottom;
    g_eax-=g_edx;
    player_add(g_edx,g_eax);
    MEM32(fp-96)=g_eax;
    MEM32(fp+16)=g_edx+g_eax;
    g_edx=MEM32(fp-16);
row:
    SPAN_AT(0x40f623);
    if (!shade_visible(fp)) goto advance;
interior:
    SPAN_AT(0x40f698);
    if (!shade_interior(fp)) goto restore;
pixel:
    SPAN_AT(0x40f760);
    if (!shade_pixel(fp)) goto emit;
mix:
    SPAN_AT(0x40f83b);
    g_edx|=g_ecx;
    g_ecx=MEM32(fp-88);
    g_eax=g_edx;
    player_test(g_eax);
emit:
    SPAN_AT(0x40f842);
    span_pixel(g_ecx,g_eax);
    g_esi+=MEM32(fp-100);
    g_edi+=MEM32(fp-40);
    g_edx=MEM32(fp-20);
    g_ebx+=g_edx;
    g_ecx+=2;
    g_eax=MEM32(fp-48);
    span_dec(g_eax,g_ebx<g_edx);
    MEM32(fp-88)=g_ecx;
    MEM32(fp-48)=--g_eax;
    if (g_eax) goto pixel;
    g_ecx=MEM32(fp+8);
restore:
    g_ebx=MEM32(fp+12);
    g_edi=MEM32(fp-28);
advance:
    SPAN_AT(0x40f870);
    MEM32(fp+28)+=MEM32(fp-104);
    step=MEM32(fp-80);
    shade_step_edges(fp,1);
    g_eax=MEM32(fp-96);
    span_dec(g_eax,g_esi<step);
    MEM32(fp-96)=--g_eax;
    if (g_eax) goto row;
    g_esi=MEM32(fp+20);
    g_edx=MEM32(fp+16);
check_bottom:
    player_sub(g_edx,g_esi);
    if ((int32_t)g_edx<(int32_t)g_esi) goto next_edges;
    polygon_close();
}

void fc_guest_polyshade(void) { shade_polygon(0); }
void fc_guest_resume_polyshade_0(void) { shade_polygon(1); }
void fc_guest_resume_polyshade_1(void) { shade_polygon(2); }
void fc_guest_resume_polyshade_2(void) { shade_polygon(3); }
void fc_guest_resume_polyshade_3(void) { shade_polygon(4); }
void fc_guest_resume_polyshade_4(void) { shade_polygon(5); }
void fc_guest_resume_polyshade_5(void) { shade_polygon(6); }
void fc_guest_resume_polyshade_6(void) { shade_polygon(7); }
void fc_guest_resume_polyshade_7(void) { shade_polygon(8); }
void fc_guest_resume_polyshade_8(void) { shade_polygon(9); }
void fc_guest_resume_polyshade_9(void) { shade_polygon(10); }
void fc_guest_resume_polyshade_10(void) { shade_polygon(11); }
void fc_guest_resume_polyshade_11(void) { shade_polygon(12); }

/* X, R, G, B, U, V, with the original non-contiguous stack slots. */
typedef struct { uint32_t x,r,g,b,u,v; } TexturedVertex;
static inline TexturedVertex texture_vertex(uint32_t packet,uint32_t index) {
    TexturedVertex p;
    p.x=polygon_x(packet,index);
    p.r=gradient_light(packet,index,0);
    p.g=gradient_light(packet,index,1);
    p.b=gradient_light(packet,index,2);
    p.u=span_byte(packet+8+2*index)<<22;
    p.v=span_byte(packet+9+2*index)<<22;
    return p;
}
static inline void texture_edge(uint32_t fp,int right) {
    TexturedVertex p=texture_vertex(g_ebx,g_eax);
    if (right) {
        MEM32(fp-76)=p.x;
        MEM32(fp-64)=p.r;
        MEM32(fp-16)=p.g;
        MEM32(fp-48)=p.b;
        MEM32(fp-20)=p.u;
        MEM32(fp-28)=p.v;
    } else {
        MEM32(fp-8)=p.x;
        MEM32(fp-60)=g_esi=p.r;
        MEM32(fp-80)=g_edi=p.g;
        MEM32(fp-44)=p.b;
        MEM32(fp-24)=p.u;
        MEM32(fp-40)=p.v;
    }
    g_eax=MEM32(fp+12);
    g_edx=p.v>>22;
    player_sub(g_eax,1);
    if ((int32_t)g_eax<=1) return;
    uint32_t scale=span_word(MEM32(fp-136)+4*g_eax);
    TexturedVertex end=texture_vertex(g_ebx,g_ecx);
    MEM32(fp+12)=scale;
    MEM32(fp-(right?116:108))=fc_span_weight(end.x-p.x,scale);
    MEM32(fp-(right?104:92))=fc_span_weight(end.r-p.r,scale);
    MEM32(fp-(right?120:100))=fc_span_weight(end.g-p.g,scale);
    MEM32(fp-(right?112:88))=fc_span_weight(end.b-p.b,scale);
    MEM32(fp-(right?124:128))=fc_span_weight(end.u-p.u,scale);
    g_ecx*=2;
    polygon_step(end.v-p.v,scale);
    MEM32(fp-(right?132:96))=g_eax;
}
static inline void texture_left(uint32_t fp) {
    g_ecx=polygon_y(g_ebx,g_eax);
    g_edx=MEM32(fp+16);
    MEM32(fp+12)=g_ecx;
    player_sub(g_edx,g_ecx);
    while ((int32_t)g_edx>=(int32_t)g_ecx) {
        g_ecx=(int32_t)(g_eax-1)<0?MEM32(fp-144):g_eax-1;
        g_edx=polygon_y(g_ebx,g_ecx);
        MEM32(fp+24)=g_edx;
        g_edx-=MEM32(fp+12);
        MEM32(fp-152)=g_ecx;
        MEM32(fp+12)=g_edx;
        if ((int32_t)g_edx>0) {
            texture_edge(fp,0);
            return;
        }
        g_edx=MEM32(fp+16);
        g_eax=g_ecx;
        g_ecx=MEM32(fp+24);
        MEM32(fp+12)=g_ecx;
        player_sub(g_edx,g_ecx);
    }
}
static inline void texture_right(uint32_t fp) {
    g_eax=MEM32(fp-148);
    g_edx=MEM32(fp+16);
    g_ecx=polygon_y(g_ebx,g_eax);
    MEM32(fp+12)=g_ecx;
    player_sub(g_edx,g_ecx);
    while ((int32_t)MEM32(fp+16)>=(int32_t)MEM32(fp+12)) {
        g_ecx=g_eax+1;
        g_edx=MEM32(fp-144);
        if ((int32_t)g_ecx>(int32_t)g_edx) g_ecx=0;
        uint32_t next=polygon_y(g_ebx,g_ecx);
        MEM32(fp-148)=g_ecx;
        g_edx=next-MEM32(fp+12);
        MEM32(fp+12)=g_edx;
        g_ebx=MEM32(fp+8);
        if ((int32_t)g_edx>0) {
            texture_edge(fp,1);
            return;
        }
        g_eax=g_ecx;
        g_ecx=MEM32(fp+16);
        MEM32(fp+12)=next;
        player_sub(g_ecx,next);
    }
}
static inline void texture_step_edges(uint32_t fp,uint32_t rows,unsigned top_clip) {
    MEM32(fp-8)+=rows*MEM32(fp-108);
    g_esi+=rows*MEM32(fp-92);
    g_edi+=rows*MEM32(fp-100);
    MEM32(fp-44)+=rows*MEM32(fp-88);
    MEM32(fp-24)+=rows*MEM32(fp-128);
    MEM32(fp-40)+=rows*MEM32(fp-96);
    MEM32(fp-60)=g_esi;
    MEM32(fp-80)=g_edi;
    /* The stock top clip advances only the second edge's X twice.
       Its light and UV components still advance once each. */
    g_edx=MEM32(fp-76)+rows*MEM32(fp-116)*(top_clip?2:1);
    g_ecx=MEM32(fp-64)+rows*MEM32(fp-104);
    MEM32(fp-16)+=rows*MEM32(fp-120);
    MEM32(fp-48)+=rows*MEM32(fp-112);
    MEM32(fp-20)+=rows*MEM32(fp-124);
    MEM32(fp-28)+=rows*MEM32(fp-132);
    MEM32(fp-76)=g_edx;
    MEM32(fp-64)=g_ecx;
}
static inline int texture_visible(uint32_t fp) {
    uint32_t first=MEM32(fp-8),second=g_edx,limit=MEM32(fp-140);
    int flipped=(int32_t)first>(int32_t)second;
    if (flipped) g_edx=limit;
    g_eax=fc_asr32(flipped?second:first,16);
    MEM32(fp-68)=g_eax;
    player_sub(g_eax,limit);
    if ((int32_t)g_eax>=(int32_t)limit) return 0;
    g_edx=fc_asr32(flipped?first:second,16);
    MEM32(fp-52)=g_edx;
    player_test(g_edx);
    if ((int32_t)g_edx<=0) return 0;
    /* Stack holds the left end of this scanline, registers the right. */
    if (flipped) {
        MEM32(fp+12)=g_ecx;
        MEM32(fp-4)=MEM32(fp-16);
        MEM32(fp+24)=MEM32(fp-48);
        MEM32(fp-56)=MEM32(fp-20);
        MEM32(fp-36)=MEM32(fp-28);
        g_eax=g_esi;
        g_ecx=g_edi;
        g_esi=MEM32(fp-44);
        g_edi=MEM32(fp-24);
        g_ebx=MEM32(fp-40);
    } else {
        MEM32(fp+12)=g_esi;
        MEM32(fp-4)=g_edi;
        MEM32(fp+24)=MEM32(fp-44);
        MEM32(fp-56)=MEM32(fp-24);
        MEM32(fp-36)=MEM32(fp-40);
        g_eax=g_ecx;
        g_ecx=MEM32(fp-16);
        g_esi=MEM32(fp-48);
        g_edi=MEM32(fp-20);
        g_ebx=MEM32(fp-28);
    }
    return 1;
}
static inline int texture_interior(uint32_t fp) {
    MEM32(fp-72)=g_ebx;
    uint32_t left=MEM32(fp-68);
    g_edx-=left;
    MEM32(fp-32)=g_edx;
    player_test(g_edx);
    if ((int32_t)g_edx<=0) return 0;
    uint32_t scale=span_word(MEM32(fp-136)+4*g_edx);
    uint32_t right=MEM32(fp-52);
    g_ebx=polygon_min(right,MEM32(fp-140))-left;
    uint32_t dr=fc_span_weight(g_eax-MEM32(fp+12),scale);
    uint32_t dg=fc_span_weight(g_ecx-MEM32(fp-4),scale);
    uint32_t db=fc_span_weight(g_esi-MEM32(fp+24),scale);
    /* These two deltas are live at 40f051 before the image and
       palette pointers replace them. */
    MEM32(fp-84)=g_edi-MEM32(fp-56);
    MEM32(fp-72)-=MEM32(fp-36);
    uint32_t du=fc_span_weight(MEM32(fp-84),scale);
    g_edx=4*fc_span_high_product(MEM32(fp-72),scale);
    uint32_t dv=(g_edx+4)&~7u;
    MEM32(fp-32)=dr;
    MEM32(fp-52)=dg;
    MEM32(fp-160)=g_esi=db;
    MEM32(fp-172)=du;
    MEM32(fp-12)=dv;
    g_eax=0u-left;
    g_ecx=left;
    g_edi=MEM32(fp-4);
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        g_ebx-=g_eax;
        g_ecx=0;
        MEM32(fp-56)+=g_eax*du;
        MEM32(fp-36)+=g_eax*dv;
        MEM32(fp+12)+=g_eax*dr;
        g_edi+=g_eax*dg;
        g_eax*=db;
        g_edx=MEM32(fp+24);
        player_add(g_edx,g_eax);
        g_edx+=g_eax;
        MEM32(fp+24)=g_edx;
    }
    return 1;
}
static inline uint32_t texture_sample(uint32_t fp) {
    uint32_t u=MEM32(fp-56),v=MEM32(fp-36);
    g_ecx=span_byte(MEM32(fp-84)+fc_span_uv(u,v,0));
    g_ebx=MEM32(fp-172);
    g_eax=MEM32(fp-12);
    MEM32(fp-56)=u+g_ebx;
    MEM32(fp-36)=g_edx=v+g_eax;
    player_test(g_ecx);
    return g_ecx;
}
static inline int texture_light(uint32_t fp) {
    uint32_t fg=span_half(MEM32(fp-72)+2*g_ecx);
    uint32_t bg=span_half(MEM32(fp-4));
    unsigned wide=span_byte(SPAN_WIDE)!=0;
    FcSpanRgb factors=fc_span_rgb((MEM32(fp+12)>>22)&63,(g_edi>>22)&63,(MEM32(fp+24)>>22)&63);
    FcSpanRgb delta=fc_span_scale(fc_span_unpack(fg,wide),factors,5);
    FcSpanRgb current=fc_span_unpack(bg,wide);
    int add=MEM32(fp-168)!=0;
    FcSpanRgb result=add?fc_span_sum(current,delta):fc_span_delta(current,delta);
    g_edx=factors.b;
    if (add) {
        g_ebx=current.g;
        g_eax=fc_span_saturate(result.b);
        g_ecx=current.b;
        g_esi=fc_span_pack(fc_span_limit(result),wide);
        player_test(g_esi);
    } else {
        g_ebx=delta.g;
        g_eax=delta.b;
        g_ecx=result.b;
        g_esi=fc_span_pack(fc_span_rgb(fc_span_saturate(result.r),
                                      fc_span_saturate(result.g),0),wide);
        player_sub(current.b,g_eax);
    }
    return add;
}
static void texture_polygon(unsigned entry) {
    if (!entry) polygon_open(188);
    uint32_t fp=g_ebp,step;
    switch (entry) {
    case 1: goto next_edges;
    case 2: goto right_tip;
    case 3: goto bounds;
    case 4: goto skip_top;
    case 5: goto row;
    case 6: goto interior;
    case 7: goto setup_pixel;
    case 8: goto pixel;
    case 9: goto zero_blue;
    case 10: goto sub_blue;
    case 11: goto emit;
    case 12: goto next_pixel;
    case 13: goto advance;
    default: break;
    }
    MEM32(fp-136)=span_word(SPAN_INV);
    MEM32(fp-164)=span_word(SPAN_PITCH);
    g_ebx=MEM32(fp+8);
    MEM32(fp-140)=span_word(SPAN_LIMIT);
    MEM32(fp-168)=span_byte(g_ebx+6)==2;
    g_esi=MEM32(fp-60);
    g_edi=MEM32(fp-80);
    g_eax=MEM32(fp+12);
    MEM32(fp-148)=MEM32(fp-152)=g_eax;
    MEM32(fp-144)=MEM32(fp+24)-1;
    goto left_tip;
next_edges:
    SPAN_AT(0x40ea44);
    g_eax=MEM32(fp-152);
left_tip:
    texture_left(fp);
right_tip:
    SPAN_AT(0x40ebdc);
    texture_right(fp);
bounds:
    SPAN_AT(0x40ed86);
    g_edx=MEM32(fp-148);
    g_eax=polygon_y(g_ebx,MEM32(fp-152));
    g_eax=polygon_min(g_eax,polygon_y(g_ebx,g_edx));
    MEM32(fp+12)=g_eax;
    g_ecx=MEM32(fp+16);
    if ((int32_t)g_ecx>=0) goto band;
    polygon_skip_top(g_ecx,g_eax);
skip_top:
    SPAN_AT(0x40edbf);
    MEM32(fp+16)=g_ecx+g_eax;
    texture_step_edges(fp,g_eax,1);
    g_eax=MEM32(fp+12);
band:
    g_edx=MEM32(fp+20);
    g_eax=polygon_min(g_eax,g_edx);
    g_ecx=MEM32(fp+16);
    if ((int32_t)g_ecx>=(int32_t)g_eax) goto check_bottom;
    g_edx=MEM32(fp-76);
    g_eax-=g_ecx;
    player_add(g_ecx,g_eax);
    MEM32(fp-156)=g_eax;
    MEM32(fp+16)=g_ecx+g_eax;
    g_ecx=MEM32(fp-64);
row:
    SPAN_AT(0x40ee92);
    if (!texture_visible(fp)) goto advance;
interior:
    SPAN_AT(0x40ef31);
    if (!texture_interior(fp)) goto restore;
setup_pixel:
    SPAN_AT(0x40f051);
    g_ecx=MEM32(fp+28)+2*g_ecx;
    MEM32(fp-4)=g_ecx;
    g_eax=MEM32(fp+8);
    g_edx=span_word(g_eax+20);
    g_eax=span_word(g_eax+16);
    MEM32(fp-84)=g_edx;
    MEM32(fp-72)=g_eax;
    player_test(g_ebx);
    if ((int32_t)g_ebx<=0) goto restore;
    MEM32(fp-68)=g_ebx;
pixel:
    SPAN_AT(0x40f074);
    if (!texture_sample(fp)) goto next_pixel;
    if (texture_light(fp)) goto emit;
    if ((int32_t)g_ecx>=0) goto sub_blue;
zero_blue:
    SPAN_AT(0x40f2cd);
    g_ecx=0;
    player_test(0);
sub_blue:
    SPAN_AT(0x40f2cf);
    g_esi|=g_ecx;
    player_test(g_esi);
emit:
    SPAN_AT(0x40f2d1);
    g_eax=MEM32(fp-4);
    span_pixel(g_eax,g_esi);
    g_esi=MEM32(fp-160);
next_pixel:
    SPAN_AT(0x40f2dd);
    MEM32(fp-4)+=2;
    g_ebx=MEM32(fp+12)+MEM32(fp-32);
    g_edx=MEM32(fp-52);
    g_edi+=g_edx;
    g_ecx=MEM32(fp+24)+g_esi;
    g_eax=MEM32(fp-68);
    span_dec(g_eax,g_ecx<g_esi);
    MEM32(fp+12)=g_ebx;
    MEM32(fp+24)=g_ecx;
    MEM32(fp-68)=--g_eax;
    if (g_eax) goto pixel;
restore:
    g_esi=MEM32(fp-60);
    g_edi=MEM32(fp-80);
    g_ebx=MEM32(fp+8);
advance:
    SPAN_AT(0x40f314);
    MEM32(fp+28)+=MEM32(fp-164);
    step=MEM32(fp-132);
    texture_step_edges(fp,1,0);
    g_eax=MEM32(fp-156);
    span_dec(g_eax,MEM32(fp-28)<step);
    MEM32(fp-156)=--g_eax;
    if (g_eax) goto row;
    g_edx=MEM32(fp+20);
    g_ecx=MEM32(fp+16);
check_bottom:
    player_sub(g_ecx,g_edx);
    if ((int32_t)g_ecx<(int32_t)g_edx) goto next_edges;
    polygon_close();
}

void fc_guest_polytexture(void) { texture_polygon(0); }
void fc_guest_resume_polytexture_0(void) { texture_polygon(1); }
void fc_guest_resume_polytexture_1(void) { texture_polygon(2); }
void fc_guest_resume_polytexture_2(void) { texture_polygon(3); }
void fc_guest_resume_polytexture_3(void) { texture_polygon(4); }
void fc_guest_resume_polytexture_4(void) { texture_polygon(5); }
void fc_guest_resume_polytexture_5(void) { texture_polygon(6); }
void fc_guest_resume_polytexture_6(void) { texture_polygon(7); }
void fc_guest_resume_polytexture_7(void) { texture_polygon(8); }
void fc_guest_resume_polytexture_8(void) { texture_polygon(9); }
void fc_guest_resume_polytexture_9(void) { texture_polygon(10); }
void fc_guest_resume_polytexture_10(void) { texture_polygon(11); }
void fc_guest_resume_polytexture_11(void) { texture_polygon(12); }
void fc_guest_resume_polytexture_12(void) { texture_polygon(13); }
