/* Polygon scan conversion. Each variant keeps its original local slots.
   This allows entry both at the command and partway through an edge or
   pixel loop. Width and RGB arithmetic wrap in the PC's 32-bit domain. */
#include "rewrite_spansvc_frame.h"
#include "math/native_integer.h"

static inline void flat_initial_colour(uint32_t packet) {
    int wide=span_byte(SPAN_WIDE)!=0;
    uint32_t first=span_byte(packet+(wide?25:26));
    uint32_t second=span_byte(packet+(wide?26:25));
    uint32_t blue=span_byte(packet+27);
    uint32_t red=wide?first:second,green=wide?second:first;
    g_ebx=fc_span_pack(fc_span_limit(fc_span_rgb(red>>2,green>>2,blue>>2)),wide);
    g_ecx=wide?fc_span_saturate(blue>>2):red<<8;
}
static inline void flat_swap_edges(uint32_t fp) {
    uint32_t start=MEM32(fp-8),left=MEM32(fp-16),right=MEM32(fp-20);
    MEM32(fp-8)=MEM32(fp-12);
    MEM32(fp-12)=start;
    MEM32(fp-20)=left;
    MEM32(fp-16)=right;
    MEM32(fp-24)=0u-MEM32(fp-24);
    MEM32(fp-4)=g_edi;
    g_edi=g_esi;
    g_esi=MEM32(fp-4);
    g_edx=right;
}
/* The row pointer is biased by minus one pixel. Width is right-exclusive
   and early clipping retains its signed width and comparison flags. */
static inline void flat_run(uint32_t fp) {
    if ((int32_t)g_edi>(int32_t)g_esi) flat_swap_edges(fp);
    g_eax=fc_asr32(g_esi,16);
    g_ecx=fc_asr32(g_edi,16);
    g_esi=g_eax-g_ecx;
    player_test(g_esi);
    if ((int32_t)g_esi<=0) return;
    g_edx=span_word(SPAN_LIMIT);
    player_sub(g_ecx,g_edx);
    if ((int32_t)g_ecx>=(int32_t)g_edx) return;
    player_test(g_eax);
    if ((int32_t)g_eax<=0) return;
    g_eax=polygon_min(g_eax,g_edx);
    g_esi=g_eax;
    g_eax=0u-g_ecx;
    if ((int32_t)g_ecx<0) g_ecx=0;
    g_esi-=g_ecx;
    g_edx=MEM32(fp+28)+2*g_ecx;
    unsigned mix=MEM8(fp+12);
    unsigned mode=mix?span_byte(SPAN_WIDE):0;
    g_eax=fc_span_al(g_eax,mode);
    player_test(g_esi);
    if ((int32_t)g_esi<=0) return;
    do {
        g_edx+=2;
        uint32_t pen=g_ebx;
        if (mix) {
            uint32_t combined=(fc_span_separate(span_half(g_edx),mode)+pen)>>1;
            uint32_t rb=combined&(mode?0xf81f:0x7c1f);
            uint32_t green=(combined>>(mode?16:15))&(mode?0x07c0:0x03e0);
            g_eax=mode?green:rb;
            g_ecx=pen=rb|green;
        }
        span_pixel(g_edx,pen);
    } while (--g_esi);
    span_dec(1,!mix && g_edx<2);
}

static void flat_polygon(unsigned entry) {
    if (!entry) polygon_open(44);
    uint32_t fp=g_ebp,flags,wide,index,reciprocal,delta,next,height;
    switch (entry) {
    case 1: goto new_pair;
    case 2: goto left_tip;
    case 3: goto left_end;
    case 4: goto right_end;
    case 5: goto bounds;
    case 6: goto skip_top;
    case 7: goto row_resume;
    case 8: goto row;
    case 9: goto advance;
    default: break;
    }
    g_esi=MEM32(fp+8);
    flat_initial_colour(g_esi);
    MEM32(fp+28)-=2;
    g_edx=MEM32(fp+24)-1;
    g_eax=MEM32(fp+12);
    MEM32(fp-12)=g_eax;
    flags=span_byte(g_esi+4);
    g_ecx=fc_span_al(g_ecx,flags);
    MEM32(fp-8)=g_eax;
    MEM32(fp-24)=UINT32_MAX;
    MEM32(fp+24)=g_edx;
    g_edi=MEM32(fp+16);
    MEM8(fp+12)=!!(flags&8);
    fc_frame_test8(flags,8);
    if (flags&8) {
        wide=span_byte(SPAN_WIDE);
        if (wide) g_ecx=g_ebx&0xf81f;
        else {
            g_ecx=fc_span_al(g_ecx,0);
            g_edx=(g_ebx&0x3e0)<<15;
        }
        g_ebx=fc_span_separate(g_ebx,wide);
        player_test(g_ebx);
    }
    goto left_tip;
new_pair:
    SPAN_AT(0x40ff25);
    g_esi=MEM32(fp+8);
    g_eax=MEM32(fp-8);
left_tip:
    SPAN_AT(0x40ff2b);
    g_edx=polygon_y(g_esi,g_eax);
    if ((int32_t)MEM32(fp+16)<(int32_t)g_edx) goto right_tip;
    polygon_wrap_index(g_eax+MEM32(fp-24),MEM32(fp+24));
left_end:
    SPAN_AT(0x40ff4b);
    height=polygon_y(g_esi,g_ecx)-g_edx;
    if ((int32_t)height>0) {
        g_edi=polygon_x(g_esi,MEM32(fp-8));
        reciprocal=span_word(span_word(SPAN_INV)+4*height);
        delta=polygon_x(g_esi,g_ecx)-g_edi;
        MEM32(fp-28)=reciprocal;
        MEM32(fp-16)=fc_span_weight(delta,reciprocal);
    }
    MEM32(fp-8)=g_ecx;
right_tip:
    index=MEM32(fp-12);
    g_eax=MEM32(fp+16);
    g_edx=polygon_y(g_esi,index);
    player_sub(g_eax,g_edx);
    if ((int32_t)g_eax<(int32_t)g_edx) {
        g_ecx=index;
        g_esi=MEM32(fp-4);
        goto bounds;
    }
    polygon_wrap_index(index-MEM32(fp-24),MEM32(fp+24));
right_end:
    SPAN_AT(0x40ffb7);
    g_eax=polygon_y(g_esi,g_ecx)-g_edx;
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        g_esi=polygon_x(g_esi,MEM32(fp-12));
        reciprocal=span_word(span_word(SPAN_INV)+4*g_eax);
        MEM32(fp-28)=reciprocal;
        MEM32(fp-4)=g_esi;
        delta=polygon_x(MEM32(fp+8),g_ecx)-g_esi;
        polygon_step(delta,reciprocal);
        MEM32(fp-20)=g_eax;
    } else g_esi=MEM32(fp-4);
    MEM32(fp-12)=g_ecx;
bounds:
    SPAN_AT(0x410011);
    g_eax=MEM32(fp+8);
    g_ecx=polygon_y(g_eax,MEM32(fp-12));
    g_ecx=polygon_min(g_ecx,polygon_y(g_eax,MEM32(fp-8)));
    g_eax=MEM32(fp+20);
    g_ecx=polygon_min(g_ecx,g_eax);
    g_edx=MEM32(fp+16);
    if ((int32_t)g_edx>=0) goto band;
    polygon_skip_top(g_edx,g_ecx);
skip_top:
    SPAN_AT(0x410048);
    g_edx+=g_eax;
    MEM32(fp+16)=g_edx;
    g_edi+=g_eax*MEM32(fp-16);
    g_eax*=MEM32(fp-20);
    g_esi=MEM32(fp-4)+g_eax;
    MEM32(fp-4)=g_esi;
band:
    if ((int32_t)g_edx>=(int32_t)g_ecx) goto check_bottom;
    g_ecx-=g_edx;
    player_add(g_edx,g_ecx);
    g_edx+=g_ecx;
    MEM32(fp-28)=g_ecx;
    MEM32(fp+16)=g_edx;
    goto row;
row_resume:
    SPAN_AT(0x41007b);
    g_esi=MEM32(fp-4);
row:
    SPAN_AT(0x41007e);
    flat_run(fp);
advance:
    SPAN_AT(0x41018b);
    MEM32(fp+28)+=span_word(SPAN_PITCH);
    g_esi=MEM32(fp-16);
    g_edi+=g_esi;
    g_ecx=MEM32(fp-20);
    g_edx=MEM32(fp-4);
    next=g_edx+g_ecx;
    g_eax=MEM32(fp-28);
    span_dec(g_eax,next<g_ecx);
    MEM32(fp-4)=g_edx=next;
    MEM32(fp-28)=--g_eax;
    if (g_eax) goto row_resume;
    g_edx=MEM32(fp+16);
check_bottom:
    player_sub(g_edx,MEM32(fp+20));
    if ((int32_t)g_edx<(int32_t)MEM32(fp+20)) goto new_pair;
    polygon_close();
}

void fc_guest_polyflat(void) { flat_polygon(0); }
void fc_guest_resume_polyflat_0(void) { flat_polygon(1); }
void fc_guest_resume_polyflat_1(void) { flat_polygon(2); }
void fc_guest_resume_polyflat_2(void) { flat_polygon(3); }
void fc_guest_resume_polyflat_3(void) { flat_polygon(4); }
void fc_guest_resume_polyflat_4(void) { flat_polygon(5); }
void fc_guest_resume_polyflat_5(void) { flat_polygon(6); }
void fc_guest_resume_polyflat_6(void) { flat_polygon(7); }
void fc_guest_resume_polyflat_7(void) { flat_polygon(8); }
void fc_guest_resume_polyflat_8(void) { flat_polygon(9); }

/* Unlike the flat path, a one-row edge keeps its old increment.
   Horizontal edges are consumed before testing the endpoint again. */
static inline void tint_colour(uint32_t fp,unsigned subtract) {
    unsigned wide=span_byte(SPAN_WIDE)!=0;
    FcSpanRgb bg=fc_span_unpack(span_half(g_esi),wide);
    FcSpanRgb change=fc_span_rgb(MEM32(fp-4),MEM32(fp-8),MEM32(fp-12));
    FcSpanRgb result=subtract?fc_span_delta(bg,change):fc_span_sum(bg,change);
    uint32_t green=fc_span_saturate(result.g)<<(wide?6:5);
    g_edx=(fc_span_saturate(result.r)<<(wide?11:10))|green;
    g_eax=result.b;
    if (subtract) {
        g_ecx=change.b;
        g_ebx=change.g;
        player_sub(bg.b,change.b);
    } else {
        g_ecx=green;
        g_ebx=change.b;
        player_sub(g_eax,31);
    }
}
static inline void tint_left(uint32_t fp) {
    g_edx=polygon_y(g_ebx,g_edi);
    player_sub(MEM32(fp+16),g_edx);
    while ((int32_t)MEM32(fp+16)>=(int32_t)g_edx) {
        g_ecx=(int32_t)(g_edi-1)<0?MEM32(fp-44):g_edi-1;
        g_esi=polygon_y(g_ebx,g_ecx);
        MEM32(fp-52)=g_ecx;
        g_eax=g_esi-g_edx;
        if ((int32_t)g_eax>0) {
            g_edx=polygon_x(g_ebx,g_edi);
            MEM32(fp+24)=g_edx;
            player_sub(g_eax,1);
            if (g_eax>1) {
                g_ecx=polygon_x(g_ebx,g_ecx)-g_edx;
                g_esi=MEM32(fp-24);
                uint32_t reciprocal=span_word(g_esi+4*g_eax);
                MEM32(fp-32)=reciprocal;
                polygon_step(g_ecx,reciprocal);
                MEM32(fp-16)=g_eax;
            }
            return;
        }
        g_eax=MEM32(fp+16);
        g_edx=g_esi;
        g_edi=g_ecx;
        player_sub(g_eax,g_edx);
    }
}
static void tint_polygon(unsigned entry) {
    if (!entry) polygon_open(68);
    uint32_t fp=g_ebp,reciprocal,left,right;
    switch (entry) {
    case 1: goto next_edges;
    case 2: goto right_tip;
    case 3: goto bounds;
    case 4: goto skip_top;
    case 5: goto ceiling;
    case 6: goto row;
    case 7: goto interior;
    case 8: goto add_pixel;
    case 9: goto max_blue;
    case 10: goto emit_add;
    case 11: goto sub_pixel;
    case 12: goto zero_blue;
    case 13: goto emit_sub;
    case 14: goto restore;
    case 15: goto advance;
    case 16: goto check_bottom;
    case 17: goto right_end;
    default: break;
    }
    MEM32(fp-24)=span_word(SPAN_INV);
    MEM32(fp-40)=span_word(SPAN_PITCH);
    g_ebx=MEM32(fp+8);
    MEM32(fp-36)=span_byte(g_ebx+6)==2;
    MEM32(fp-28)=span_word(SPAN_LIMIT);
    MEM32(fp-44)=MEM32(fp+24)-1;
    g_edi=MEM32(fp+12);
    MEM32(fp-48)=MEM32(fp-52)=g_edi;
    for (unsigned i=0;i<3;i++) {
        g_ecx=span_byte(g_ebx+25+i);
        g_eax=127-g_ecx;
        MEM32(fp-4-4*i)=fc_span_saturate(g_ecx>>2);
    }
    goto left_tip;
next_edges:
    SPAN_AT(0x40fa69);
    g_edi=MEM32(fp-52);
left_tip:
    tint_left(fp);
right_tip:
    SPAN_AT(0x40fad8);
    g_edi=MEM32(fp-48);
    g_eax=MEM32(fp+16);
    g_edx=polygon_y(g_ebx,g_edi);
    player_sub(g_eax,g_edx);
    while ((int32_t)g_eax>=(int32_t)g_edx) {
        g_ecx=g_edi+1;
        if ((int32_t)g_ecx>(int32_t)MEM32(fp-44)) g_ecx=0;
        g_esi=polygon_y(g_ebx,g_ecx);
        MEM32(fp-48)=g_ecx;
        g_eax=g_esi-g_edx;
        player_test(g_eax);
        if ((int32_t)g_eax>0) goto right_end;
        g_eax=MEM32(fp+16);
        g_edx=g_esi;
        g_edi=g_ecx;
        player_sub(g_eax,g_edx);
    }
    g_edi=MEM32(fp+12);
    goto bounds;
right_end:
    SPAN_AT(0x40fd88);
    g_edi=polygon_x(g_ebx,g_edi);
    MEM32(fp+12)=g_edi;
    player_sub(g_eax,1);
    if ((int32_t)g_eax>1) {
        g_ecx=polygon_x(g_ebx,g_ecx)-g_edi;
        reciprocal=span_word(MEM32(fp-24)+4*g_eax);
        MEM32(fp-32)=reciprocal;
        polygon_step(g_ecx,reciprocal);
        MEM32(fp-20)=g_eax;
    }
bounds:
    SPAN_AT(0x40fb15);
    g_ecx=polygon_y(g_ebx,MEM32(fp-52));
    g_eax=polygon_y(g_ebx,MEM32(fp-48));
    g_ecx=polygon_min(g_ecx,g_eax);
    g_edx=MEM32(fp+16);
    player_test(g_edx);
    if ((int32_t)g_edx>=0) {
        g_edx=MEM32(fp+24);
        goto ceiling;
    }
    polygon_skip_top(g_edx,g_ecx);
skip_top:
    SPAN_AT(0x40fb40);
    MEM32(fp+16)=g_edx+g_eax;
    g_esi=g_eax*MEM32(fp-16);
    g_eax*=MEM32(fp-20);
    g_edx=MEM32(fp+24)+g_esi;
    player_add(g_edi,g_eax);
    g_edi+=g_eax;
    MEM32(fp+24)=g_edx;
    MEM32(fp+12)=g_edi;
ceiling:
    SPAN_AT(0x40fb61);
    g_esi=MEM32(fp+20);
    g_ecx=polygon_min(g_ecx,g_esi);
    g_eax=MEM32(fp+16);
    player_sub(g_eax,g_ecx);
    if ((int32_t)g_eax>=(int32_t)g_ecx) goto check_bottom;
    g_ecx-=g_eax;
    player_add(g_eax,g_ecx);
    g_eax+=g_ecx;
    MEM32(fp-32)=g_ecx;
    MEM32(fp+16)=g_eax;
row:
    SPAN_AT(0x40fb7f);
    left=polygon_min(g_edx,g_edi);
    right=left==g_edx?g_edi:g_edx;
    g_esi=MEM32(fp-28);
    g_ecx=fc_asr32(left,16);
    player_sub(g_ecx,g_esi);
    if ((int32_t)g_ecx>=(int32_t)g_esi) goto advance;
    g_eax=fc_asr32(right,16);
    player_test(g_eax);
    if ((int32_t)g_eax<=0) goto advance;
interior:
    SPAN_AT(0x40fbbf);
    g_edx=g_eax-g_ecx;
    player_test(g_edx);
    if ((int32_t)g_edx<=0) goto advance;
    right=polygon_min(g_eax,g_esi);
    if ((int32_t)g_ecx<0) g_ecx=0;
    g_edx=right-g_ecx;
    g_eax=MEM32(fp+28);
    g_esi=g_eax+2*g_ecx;
    player_test(g_edx);
    if ((int32_t)g_edx<=0) goto advance;
    g_edi=g_edx;
    if (!MEM32(fp-36)) goto sub_pixel;
add_pixel:
    SPAN_AT(0x40fbfa);
    tint_colour(fp,0);
    if ((int32_t)g_eax<=31) goto emit_add;
max_blue:
    SPAN_AT(0x40fc93);
    g_eax=31;
emit_add:
    SPAN_AT(0x40fc98);
    g_edx|=g_eax;
    span_pixel(g_esi,g_edx);
    g_esi+=2;
    span_dec(g_edi,g_esi<2);
    if (--g_edi) goto add_pixel;
    goto restore;
sub_pixel:
    SPAN_AT(0x40fcb6);
    tint_colour(fp,1);
    if ((int32_t)g_eax>=0) goto emit_sub;
zero_blue:
    SPAN_AT(0x40fd31);
    g_eax=0;
    player_test(0);
emit_sub:
    SPAN_AT(0x40fd33);
    g_edx|=g_eax;
    span_pixel(g_esi,g_edx);
    g_esi+=2;
    span_dec(g_edi,g_esi<2);
    if (--g_edi) goto sub_pixel;
restore:
    SPAN_AT(0x40fd42);
    g_ebx=MEM32(fp+8);
    g_edi=MEM32(fp+12);
advance:
    SPAN_AT(0x40fd48);
    MEM32(fp+28)+=MEM32(fp-40);
    g_esi=MEM32(fp-16);
    g_edx=MEM32(fp+24)+g_esi;
    g_ecx=MEM32(fp-20);
    g_edi+=g_ecx;
    g_eax=MEM32(fp-32);
    span_dec(g_eax,g_edi<g_ecx);
    MEM32(fp+24)=g_edx;
    MEM32(fp+12)=g_edi;
    MEM32(fp-32)=--g_eax;
    if (g_eax) goto row;
    g_esi=MEM32(fp+20);
    g_eax=MEM32(fp+16);
check_bottom:
    SPAN_AT(0x40fd79);
    player_sub(g_eax,g_esi);
    if ((int32_t)g_eax<(int32_t)g_esi) goto next_edges;
    polygon_close();
}

void fc_guest_polytint(void) { tint_polygon(0); }
void fc_guest_resume_polytint_0(void) { tint_polygon(1); }
void fc_guest_resume_polytint_1(void) { tint_polygon(2); }
void fc_guest_resume_polytint_2(void) { tint_polygon(3); }
void fc_guest_resume_polytint_3(void) { tint_polygon(4); }
void fc_guest_resume_polytint_4(void) { tint_polygon(5); }
void fc_guest_resume_polytint_5(void) { tint_polygon(6); }
void fc_guest_resume_polytint_6(void) { tint_polygon(7); }
void fc_guest_resume_polytint_7(void) { tint_polygon(8); }
void fc_guest_resume_polytint_8(void) { tint_polygon(9); }
void fc_guest_resume_polytint_9(void) { tint_polygon(10); }
void fc_guest_resume_polytint_10(void) { tint_polygon(11); }
void fc_guest_resume_polytint_11(void) { tint_polygon(12); }
void fc_guest_resume_polytint_12(void) { tint_polygon(13); }
void fc_guest_resume_polytint_13(void) { tint_polygon(14); }
void fc_guest_resume_polytint_14(void) { tint_polygon(15); }
void fc_guest_resume_polytint_15(void) { tint_polygon(16); }
void fc_guest_resume_polytint_16(void) { tint_polygon(17); }

static inline void indexed_edge(uint32_t fp,int right) {
    uint32_t index=right?MEM32(fp+24):g_ebx;
    uint32_t x=polygon_x(g_esi,index);
    uint32_t base=g_esi+2*index;
    uint32_t u,v;
    if (right) {
        v=span_byte(base+9)<<22;
        u=span_byte(base+8)<<22;
        MEM32(fp-12)=x;
        MEM32(fp-16)=u;
        MEM32(fp-20)=v;
        MEM32(fp+24)=2*index;
        g_ebx=u;
        g_edi=MEM32(fp+12);
    } else {
        u=span_byte(base+8)<<22;
        v=span_byte(base+9)<<22;
        MEM32(fp+12)=x;
        MEM32(fp-4)=u;
        MEM32(fp-8)=v;
        g_edi=x;
        g_ebx=v;
    }
    player_sub(g_eax,1);
    g_edx=v>>22;
    if ((int32_t)g_eax<=1) return;
    uint32_t recip=span_word(MEM32(fp-56)+4*g_eax);
    uint32_t step=fp-(right?40:28);
    MEM32(fp+24)=recip;
    MEM32(step)=fc_span_weight(polygon_x(g_esi,g_ecx)-x,recip);
    g_ecx*=2;
    MEM32(step-4)=fc_span_weight((span_byte(g_esi+g_ecx+8)<<22)-u,recip);
    polygon_step((span_byte(g_esi+g_ecx+9)<<22)-v,recip);
    MEM32(step-8)=g_eax;
}
static inline void indexed_issue(uint32_t fp) {
    /* The original dispatches the seventh argument. Never bake in a
       particular nibble/byte/light worker or an address from a fixture. */
    uint32_t parent=g_cur_func;
    uint32_t args=g_esp-28;
    MEM32(args+24)=g_ebx;
    MEM32(args+20)=g_edx;
    MEM32(args+16)=g_ecx;
    MEM32(args+12)=g_edi;
    MEM32(args+8)=MEM32(fp+24);
    g_ecx=MEM32(fp+28);
    g_eax=MEM32(fp+8);
    g_edx=g_ecx+2*g_esi;
    MEM32(args+4)=g_edx;
    MEM32(args)=g_eax;
    g_esp=args;
    uint32_t target=MEM32(fp+32);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) {
        g_esp-=4;
        MEM32(g_esp)=RECOMP_RETADDR;
        child();
        g_cur_func=parent;
    } else g_eax=0;
    player_add(g_esp,28);
    g_esp+=28;
}
static inline void indexed_interior(uint32_t fp) {
    g_ebx=g_eax-g_esi;
    MEM32(fp-24)=g_edx;
    player_test(g_ebx);
    if ((int32_t)g_ebx>0) {
        /* Use the original width to derive du/dv, before right and
           left clips reduce the number of submitted pixels. */
        uint32_t limit=MEM32(fp-52);
        uint32_t recip=span_word(MEM32(fp-56)+4*g_ebx);
        MEM32(fp-60)=recip;
        if ((int32_t)g_eax>(int32_t)limit) g_ebx-=g_eax-limit;
        uint32_t u=MEM32(fp+24);
        MEM32(fp-72)=g_ecx-u;
        MEM32(fp-24)=g_edx-g_edi;
        g_ecx=fc_span_weight(g_ecx-u,recip);
        g_edx=fc_span_weight(g_edx-g_edi,recip);
        uint32_t skip=0u-g_esi;
        player_test(skip);
        if ((int32_t)skip>0) {
            g_ebx-=skip;
            MEM32(fp-72)=g_ebx;
            MEM32(fp+24)=u+skip*g_ecx;
            g_edi=MEM32(fp-64);
            g_esi=0;
            player_add(g_edi,skip*g_edx);
            g_edi+=skip*g_edx;
        }
        indexed_issue(fp);
    }
    g_ebx=MEM32(fp-16);
    g_edi=MEM32(fp+12);
}
static void indexed_polygon(unsigned entry) {
    if (!entry) polygon_open(100);
    uint32_t fp=g_ebp,step,index,height;
    switch (entry) {
    case 1: goto next_edges;
    case 2: goto right_tip;
    case 3: goto retain_right;
    case 4: goto bounds;
    case 5: goto skip_top;
    case 6: goto row;
    case 7: goto interior;
    case 8: goto advance;
    case 9: goto left_end;
    default: break;
    }
    MEM32(fp-56)=span_word(SPAN_INV);
    g_edx=MEM32(fp+24)-1;
    g_ecx=span_word(SPAN_LIMIT);
    g_eax=MEM32(fp+12);
    MEM32(fp-52)=g_ecx;
    MEM32(fp-80)=MEM32(fp-84)=g_eax;
    MEM32(fp-76)=g_edx;
    goto left_tip;
next_edges:
    SPAN_AT(0x40e5fc);
    g_eax=MEM32(fp-84);
left_tip:
    g_esi=MEM32(fp+8);
    g_ebx=g_eax;
    g_edi=polygon_y(g_esi,g_ebx);
    player_sub(MEM32(fp+16),g_edi);
    while ((int32_t)MEM32(fp+16)>=(int32_t)g_edi) {
        g_ecx=(int32_t)(g_ebx-1)<0?MEM32(fp-76):g_ebx-1;
        g_edx=polygon_y(g_esi,g_ecx);
        g_eax=g_edx-g_edi;
        MEM32(fp-84)=g_ecx;
        player_test(g_eax);
        if ((int32_t)g_eax>0) goto left_end;
        g_eax=MEM32(fp+16);
        g_edi=g_edx;
        g_ebx=g_ecx;
        player_sub(g_eax,g_edi);
    }
    g_edi=MEM32(fp+12);
    goto right_tip;
left_end:
    SPAN_AT(0x40e930);
    indexed_edge(fp,0);
right_tip:
    SPAN_AT(0x40e63a);
    g_eax=MEM32(fp-80);
    MEM32(fp+24)=g_eax;
    g_ebx=polygon_y(g_esi,g_eax);
    player_sub(MEM32(fp+16),g_ebx);
    while ((int32_t)MEM32(fp+16)>=(int32_t)g_ebx) {
        g_ecx=MEM32(fp+24)+1;
        if ((int32_t)g_ecx>(int32_t)MEM32(fp-76)) g_ecx=0;
        g_edx=polygon_y(g_esi,g_ecx);
        g_eax=g_edx-g_ebx;
        MEM32(fp-80)=g_ecx;
        if ((int32_t)g_eax>0) {
            indexed_edge(fp,1);
            goto bounds;
        }
        g_eax=MEM32(fp+16);
        g_ebx=g_edx;
        MEM32(fp+24)=g_ecx;
        player_sub(g_eax,g_ebx);
    }
retain_right:
    SPAN_AT(0x40e730);
    g_ebx=MEM32(fp-16);
bounds:
    SPAN_AT(0x40e733);
    index=MEM32(fp-84);
    g_ecx=polygon_y(g_esi,index);
    g_ecx=polygon_min(g_ecx,polygon_y(g_esi,MEM32(fp-80)));
    g_eax=MEM32(fp+20);
    g_ecx=polygon_min(g_ecx,g_eax);
    g_edx=MEM32(fp+16);
    if ((int32_t)g_edx>=0) goto band;
    polygon_skip_top(g_edx,g_ecx);
skip_top:
    SPAN_AT(0x40e767);
    MEM32(fp+16)=g_edx+g_eax;
    g_edi+=g_eax*MEM32(fp-28);
    MEM32(fp-4)+=g_eax*MEM32(fp-32);
    MEM32(fp-8)+=g_eax*MEM32(fp-36);
    g_esi=MEM32(fp-12)+g_eax*MEM32(fp-40);
    g_ebx+=g_eax*MEM32(fp-44);
    g_edx=MEM32(fp-20)+g_eax*MEM32(fp-48);
    MEM32(fp+12)=g_edi;
    MEM32(fp-12)=g_esi;
    MEM32(fp-16)=g_ebx;
    MEM32(fp-20)=g_edx;
band:
    g_eax=MEM32(fp+16);
    if ((int32_t)g_eax>=(int32_t)g_ecx) goto check_bottom;
    g_edx=MEM32(fp-8);
    height=g_ecx-g_eax;
    player_add(g_eax,height);
    MEM32(fp-68)=height;
    MEM32(fp+16)=g_ecx;
    g_ecx=MEM32(fp-4);
    g_eax=MEM32(fp-12);
row:
    SPAN_AT(0x40e7d6);
    if ((int32_t)g_edi>(int32_t)g_eax) {
        g_esi=fc_asr32(g_eax,16);
        g_eax=MEM32(fp-52);
        player_sub(g_esi,g_eax);
        if ((int32_t)g_esi>=(int32_t)g_eax) goto advance;
        g_eax=fc_asr32(g_edi,16);
        player_test(g_eax);
        if ((int32_t)g_eax<=0) goto advance;
        g_edi=MEM32(fp-20);
        g_ecx=MEM32(fp-4);
        g_edx=MEM32(fp-8);
        MEM32(fp+24)=g_ebx;
    } else {
        g_esi=fc_asr32(g_edi,16);
        player_sub(g_esi,MEM32(fp-52));
        if ((int32_t)g_esi>=(int32_t)MEM32(fp-52)) goto advance;
        g_eax=fc_asr32(g_eax,16);
        player_test(g_eax);
        if ((int32_t)g_eax<=0) goto advance;
        g_edi=g_edx;
        g_edx=MEM32(fp-20);
        MEM32(fp+24)=g_ecx;
        g_ecx=g_ebx;
    }
    MEM32(fp-64)=g_edi;
interior:
    SPAN_AT(0x40e82e);
    indexed_interior(fp);
advance:
    SPAN_AT(0x40e8cb);
    MEM32(fp+28)+=span_word(SPAN_PITCH);
    g_ecx=MEM32(fp-4)+MEM32(fp-32);
    g_edi+=MEM32(fp-28);
    g_edx=MEM32(fp-8)+MEM32(fp-36);
    g_eax=MEM32(fp-12)+MEM32(fp-40);
    g_ebx+=MEM32(fp-44);
    step=MEM32(fp-48);
    MEM32(fp-20)+=step;
    g_esi=MEM32(fp-68);
    span_dec(g_esi,MEM32(fp-20)<step);
    MEM32(fp+12)=g_edi;
    MEM32(fp-4)=g_ecx;
    MEM32(fp-8)=g_edx;
    MEM32(fp-12)=g_eax;
    MEM32(fp-16)=g_ebx;
    MEM32(fp-68)=--g_esi;
    if (g_esi) goto row;
    g_eax=MEM32(fp+16);
check_bottom:
    player_sub(g_eax,MEM32(fp+20));
    if ((int32_t)g_eax<(int32_t)MEM32(fp+20)) goto next_edges;
    polygon_close();
}

void fc_guest_polyindexed(void) { indexed_polygon(0); }
void fc_guest_resume_polyindexed_0(void) { indexed_polygon(1); }
void fc_guest_resume_polyindexed_1(void) { indexed_polygon(2); }
void fc_guest_resume_polyindexed_2(void) { indexed_polygon(3); }
void fc_guest_resume_polyindexed_3(void) { indexed_polygon(4); }
void fc_guest_resume_polyindexed_4(void) { indexed_polygon(5); }
void fc_guest_resume_polyindexed_5(void) { indexed_polygon(6); }
void fc_guest_resume_polyindexed_6(void) { indexed_polygon(7); }
void fc_guest_resume_polyindexed_7(void) { indexed_polygon(8); }
void fc_guest_resume_polyindexed_8(void) { indexed_polygon(9); }
