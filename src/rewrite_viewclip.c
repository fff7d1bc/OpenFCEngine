/* In-place PC clipping for projected reticle and strand lines.
   A clipped diagonal is classified again after its x coordinates
   change. This preserves rejection and axis degeneracy after rounding. */
#include "rewrite_viewclip_frame.h"
#include "rewrite_view_layout.h"

enum {
    VC_LIMIT=0x4a1d4c, VC_MINUS_WIDTH=0x484660, VC_HEIGHT=0x484664,
    VC_MIN_Y=16, VC_MAX_X=20, VC_MAX_Y=24, VC_FIRST_X=28,
    VC_SECOND_PASS=32, VC_TOP_X=36, VC_BOTTOM_X=40,
    VC_Y2=44, VC_X2=48, VC_X1=52, VC_Y1=56,
    VC_P=64, VC_Q=68
};
enum ViewLinePhase {
    VC_CLASSIFY, VC_FIRST_X_CAST, VC_SECOND_X_CAST, VC_END_VERTICAL,
    VC_END_HORIZONTAL, VC_SECOND_Y
};

static void vc_finish(uint32_t s,int visible) {
    g_eax=(g_eax&0xffffff00u)|(unsigned)visible;
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,44);
    g_esp=s+64;
}

/* Signed bounds exist only during classification. Three words are
   reused for the slope, a projected value and the second-pass latch. */
static enum ViewLineDecision vc_classify(uint32_t s) {
    FC_VIEWCLIP_CUT(0x43497f);
    g_eax=vc_i16(vc_half(g_ebp));
    g_esi=fc_frame_low16(g_esi,vc_half(g_ebx));
    g_edx=fc_frame_low16(g_edx,vc_half(g_ebp+2));
    int32_t x2=(int32_t)g_eax;
    g_eax=fc_frame_low16(g_eax,vc_half(g_ebx+2));
    g_edi=vc_i16(g_esi);
    g_ecx=vc_i16(g_eax);
    int32_t x1=(int32_t)g_edi,y1=(int32_t)g_ecx,y2=(int16_t)g_edx;
    MEM32(s+VC_X2)=(uint32_t)x2;
    MEM32(s+VC_X1)=(uint32_t)x1;
    MEM32(s+VC_Y2)=(uint32_t)y2;
    MEM32(s+VC_Y1)=(uint32_t)y1;
    MEM32(s+VC_FIRST_X)=(uint32_t)x1;
    FcClipBounds y=fc_clip_bounds(y1,y2,y1>y2);
    MEM32(s+VC_MIN_Y)=(uint32_t)y.low;
    MEM32(s+VC_MAX_Y)=(uint32_t)y.high;
    if (y1>y2) g_ebp=MEM32(s+VC_Q);
    /* Orientation is decided by a fresh read of Q. Keep the original
       endpoint value for the bounds even if that read is aliased. */
    FcClipBounds x=fc_clip_bounds(x1,x2,x1>(int16_t)vc_half(g_ebp));
    MEM32(s+VC_MAX_X)=(uint32_t)x.high;
    if (fc_clip_offscreen(x,y)) return VC_REJECT;
    g_ebx=vc_word(VC_LIMIT);
    enum ViewLineDecision window=fc_clip_window(x,y,(int32_t)g_ebx);
    if (window!=VC_PARTIAL) return window;
    g_ebp=MEM32(s+VC_Q);
    if ((uint16_t)g_esi==vc_half(g_ebp)) return VC_VERTICAL;
    if (y1==y2) return VC_HORIZONTAL;
    g_eax=MEM32(s+VC_SECOND_PASS);
    return g_eax?VC_PROJECT_Y:VC_PROJECT_X;
}

/* The four entry paths on an axis keep the original upper return
   bits. The caller tests AL only. Both endpoint stores are visible. */
static void vc_vertical(uint32_t s,int resume) {
    if (!resume) {
        g_ecx=MEM32(s+VC_P);
        g_eax=fc_frame_low16(g_eax,vc_half(g_ecx+2));
        if ((int16_t)g_eax<0) {
            g_eax=0;
            player_test(0);
        } else {
            fc_frame_cmp16(g_eax,VC_HEIGHT_MAX);
            g_eax=fc_clip_axis((int16_t)g_eax,VC_HEIGHT_MAX);
        }
    }
    FC_VIEWCLIP_CUT(0x434b5c);
    vc_set_half(g_ecx+2,g_eax);
    int32_t y=(int16_t)vc_half(g_ebp+2);
    g_eax=fc_clip_axis(y,VC_HEIGHT_MAX);
    vc_set_half(g_ebp+2,g_eax);
}
static void vc_horizontal(uint32_t s,int resume) {
    if (!resume) {
        g_ecx=MEM32(s+VC_P);
        int32_t x=(int16_t)vc_half(g_ecx);
        if (x<0) {
            g_eax=0;
            player_test(0);
        } else {
            player_sub((uint32_t)x,g_ebx);
            g_eax=fc_clip_axis(x,g_ebx);
        }
    }
    FC_VIEWCLIP_CUT(0x434bbc);
    vc_set_half(g_ecx,g_eax);
    int32_t x=(int16_t)vc_half(g_ebp);
    if (x<0) g_eax=0;
    else {
        g_ecx=vc_word(VC_LIMIT);
        g_eax=fc_clip_axis(x,g_ecx);
    }
    vc_set_half(g_ebp,g_eax);
}

static void vc_end_x(uint32_t s,enum ViewLinePhase phase) {
    if (phase==VC_SECOND_X_CAST) goto store_second;
    if (phase==VC_FIRST_X_CAST) goto store_first;
    {
        g_ecx-=MEM32(s+VC_Y2);
        g_eax=MEM32(s+VC_X2);
        g_edx=g_edi-g_eax;
        MEM32(s+VC_X2)=g_ecx;
        MEM32(s+VC_Y2)=g_edx;
        double height=vc_float(vc_word(VC_HEIGHT));
        double minus_width=vc_float(vc_word(VC_MINUS_WIDTH));
        ViewClipCrossings v=viewclip_crossings((int32_t)MEM32(s+VC_X1),(int32_t)MEM32(s+VC_Y1),
                                               (int32_t)g_edx,(int32_t)g_ecx,
                                               minus_width,height,(g_fpu_cw&0x300u)==0);
        MEM32(s+VC_MAX_X)=vc_bits(v.slope);
        MEM32(s+VC_TOP_X)=vc_bits(v.top);
        MEM32(s+VC_FIRST_X)=vc_bits(v.right);
        MEM32(s+VC_BOTTOM_X)=vc_bits(v.bottom);
        vc_fp_space();
        vc_push(v.left);
        uint32_t limit=g_ebx;
        g_ebx=MEM32(s+VC_P);
        if ((int16_t)g_esi<0) {
            vc_test16(g_esi);
            vc_push(v.left);
            vc_set_half(g_ebx,0);
        } else {
            if ((int32_t)g_edi<=(int32_t)limit) goto second;
            player_sub(g_edi,limit);
            g_eax=fc_frame_low16(g_eax,vc_half(VC_LIMIT));
            vc_push(v.right);
            vc_set_half(g_ebx,g_eax);
        }
    }
store_first:
    FC_VIEWCLIP_CUT(0x434af5);
    vc_cast(0x434af5);
    vc_set_half(g_ebx+2,g_eax);
second:
    /* The left intercept remains live here. A nonnegative x drops it,
       and a right clip reloads the precomputed binary32 crossing. */
    g_eax=fc_frame_low16(g_eax,vc_half(g_ebp));
    if ((int16_t)g_eax<0) {
        vc_test16(g_eax);
        vc_set_half(g_ebp,0);
    } else {
        g_ecx=vc_i16(g_eax);
        vc_drop();
        g_eax=vc_word(VC_LIMIT);
        player_sub(g_ecx,g_eax);
        if ((int32_t)g_ecx<=(int32_t)g_eax) goto recheck;
        vc_push(vc_float(MEM32(s+VC_FIRST_X)));
        vc_set_half(g_ebp,g_eax);
    }
store_second:
    FC_VIEWCLIP_CUT(0x434b25);
    vc_cast(0x434b25);
    vc_set_half(g_ebp+2,g_eax);
recheck:
    MEM32(s+VC_SECOND_PASS)=1;
}

static void vc_project_y(uint32_t s,uint32_t point,uint32_t top_site,uint32_t bottom_site) {
    g_eax=fc_frame_low16(g_eax,vc_half(point+2));
    int above=(int16_t)g_eax<0;
    if (above) vc_test16(g_eax);
    else {
        fc_frame_cmp16(g_eax,VC_HEIGHT_MAX);
        if ((int16_t)g_eax<=VC_HEIGHT_MAX) return;
    }
    vc_push(vc_float(MEM32(s+(above?VC_TOP_X:VC_BOTTOM_X))));
    vc_cast(above?top_site:bottom_site);
    vc_set_half(point,g_eax);
    vc_set_half(point+2,above?0:VC_HEIGHT_MAX);
}
static void vc_end_y(uint32_t s,int resume) {
    if (!resume) {
        g_esi=MEM32(s+VC_P);
        vc_project_y(s,g_esi,0x434c06,0x434c20);
    }
    FC_VIEWCLIP_CUT(0x434c2e);
    vc_project_y(s,g_ebp,0x434c3b,0x434c5e);
}

/* Each resume enters on the same frame below the two caller arguments.
   Axis and y continuations finish here. Both x continuations reclassify. */
static void vc_continue(enum ViewLinePhase phase) {
    uint32_t s=g_esp;
    if (phase==VC_FIRST_X_CAST || phase==VC_SECOND_X_CAST) vc_end_x(s,phase);
    for (;;) {
        enum ViewLineDecision decision;
        if (phase==VC_END_VERTICAL) decision=VC_VERTICAL;
        else if (phase==VC_END_HORIZONTAL) decision=VC_HORIZONTAL;
        else if (phase==VC_SECOND_Y) decision=VC_PROJECT_Y;
        else decision=vc_classify(s);
        if (decision==VC_PROJECT_X) {
            vc_end_x(s,VC_CLASSIFY);
            continue;
        }
        if (decision==VC_VERTICAL) vc_vertical(s,phase==VC_END_VERTICAL);
        if (decision==VC_HORIZONTAL) vc_horizontal(s,phase==VC_END_HORIZONTAL);
        if (decision==VC_PROJECT_Y) vc_end_y(s,phase==VC_SECOND_Y);
        vc_finish(s,decision!=VC_REJECT);
        return;
    }
}

void fc_guest_clipviewline(void) {
    uint32_t s=g_esp-60;
    uint8_t layout=vc_byte(PC_SPLIT);
    MEM32(s+12)=g_ebx;
    g_ebx=MEM32(s+VC_P);
    MEM32(s+8)=g_ebp;
    g_ebp=MEM32(s+VC_Q);
    MEM32(s+4)=g_esi;
    MEM32(s)=g_edi;
    MEM32(s+VC_SECOND_PASS)=0;
    g_eax=viewclip_limit(layout);
    player_add(g_eax-VC_FULL_WIDTH_MAX,VC_FULL_WIDTH_MAX);
    vc_set_word(VC_LIMIT,g_eax);
    g_esp=s;
    vc_continue(VC_CLASSIFY);
}
void fc_guest_resume_clipviewline_0(void) { vc_continue(VC_CLASSIFY); }
void fc_guest_resume_clipviewline_1(void) { vc_continue(VC_FIRST_X_CAST); }
void fc_guest_resume_clipviewline_2(void) { vc_continue(VC_SECOND_X_CAST); }
void fc_guest_resume_clipviewline_3(void) { vc_continue(VC_END_VERTICAL); }
void fc_guest_resume_clipviewline_4(void) { vc_continue(VC_END_HORIZONTAL); }
void fc_guest_resume_clipviewline_5(void) { vc_continue(VC_SECOND_Y); }
