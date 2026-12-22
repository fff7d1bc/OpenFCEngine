/* Software drawing control and fan setup. Relative targets are ordinary
   guest data. Re-read them at every patched call and tail, including on
   direct restarts. Only the selector consults the mode table. */
#include "core/play_session.h"
#include "rewrite_rasterdispatch_frame.h"
#include "rewrite_raster_layout.h"

enum {
    RD_COLUMN=0x48ce08, RD_CPU=0x48ce0c,
    RD_LAST=0x48cd0c, RD_TABLE=0x48cd10, RD_SAVED=0x48ce00, RD_NEAREST=0x48ce02,
    RD_CHOP=0x48ce04, RD_TRI_CALL=0x45b30f, RD_POLY_CALL=0x45b331,
    RD_EDGE_JUMP=0x45b74f, RD_SPAN_JUMP=0x45b7c6,
    RD_BOX=0x48c9a0, RD_CLIP=0x48c980, RD_ORDER=0x48ccf0, RD_NEIGHBOURS=0x48ccf4,
    RD_MULTIPLY=0x48da20,
    RD_LEFT_VERTEX=0x48ccac, RD_RIGHT_VERTEX=0x48ccb0, RD_LEFT=0x48c9b0, RD_RIGHT=0x48cc80,
    RD_ONE=0x48cd00, RD_SCALE=0x48cd04, RD_DX=0x48ccb8,
    RD_ROW_Y=0x48ccb4, RD_FRAME=0x511dc4, RD_PITCH=0x511f98
};

static void rd_query_cpu(uint32_t pc) {
    CPUID_impl(g_eax,g_ebx,g_ecx,g_edx);
    RD_TRACE(RD_CPUID,pc,pc+2);
    (void)pc;
}

/* Probe ID as the guest does, including the three stack writes. The
   ordinary non-MSVC runtime leaves the leaf-zero inputs untouched.
   A guest with no leaf one retains CPU value 4 and the primary column. */
static void rd_detect_cpu(void) {
    const uint32_t id=1u<<21;
    uint32_t flags=recomp_eflags(g_flag_k,g_flag_a,g_flag_b,g_flag_cf,1);
    raster_push(flags);
    uint32_t original=raster_pop();
    g_ebx=original&id;
    raster_push(original^id);
    uint32_t changed=raster_pop();
    raster_push(recomp_eflags(FK_EFLAGS,changed,0,changed&1,1));
    g_eax=raster_pop()&id;
    raster_compare(g_eax,g_ebx);
    if (g_eax==g_ebx) return;
    g_eax=0;
    raster_test(0);
    rd_query_cpu(0x45b248);
    raster_compare(g_eax,1);
    if ((int32_t)g_eax<1) return;
    g_eax=1;
    rd_query_cpu(0x45b254);
    raster_store(RD_CPU,(g_eax>>8)&31u,1);
    uint32_t family=raster_byte(RD_CPU);
    rd_cmp_byte(family,6);
    if (family>=6) {
        raster_test(g_edx&0x8000u);
        if (g_edx&0x8000u) {
            raster_store(RD_CPU,6,1);
            raster_put(RD_COLUMN,4);
            return;
        }
    }
    raster_store(RD_CPU,5,1);
}

void fc_guest_rasterinit(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_check_pixel_format();
#endif
    /* PUSHAD includes the incoming ESP. POPAD skips that slot. */
    const uint32_t saved[]={g_edi,g_esi,g_ebp,g_esp,g_ebx,g_edx,g_ecx,g_eax};
    g_esp-=32;
    for (unsigned i=0;i<8;i++) {
        uint32_t slot=g_esp+4*i;
        MEM32(slot)=saved[i];
    }
    raster_put(RD_COLUMN,0);
    raster_store(RD_CPU,4,1);
    raster_store(RD_CPU+1,0,1);
    uint32_t flag=raster_byte(RD_CPU+2);
    rd_cmp_byte(flag,1);
    if (flag==1) raster_store(RD_CPU,5,1);
    else rd_detect_cpu();

    g_edi=raster_pop();
    g_esi=raster_pop();
    g_ebp=raster_pop();
    g_esp+=4;
    g_ebx=raster_pop();
    g_edx=raster_pop();
    g_ecx=raster_pop();
    g_eax=raster_pop();
    rd_leave(0x45b293);
}

void fc_guest_rasterselect(void) {
    g_eax=raster_slot(g_esp+4);
    g_ecx=raster_word(RD_LAST);
    raster_compare(g_eax,g_ecx);
    /* The cache key is the mode alone. An intervening column change
       leaves the prior target words alone on a hit. */
    if (g_eax!=g_ecx) {
        raster_put(RD_LAST,g_eax);
        uint32_t row=RD_TABLE+16*g_eax;
        raster_push(g_ebx);
        uint32_t setup=raster_word(row);
        uint32_t edge=raster_word(row+4);
        raster_put(RD_TRI_CALL+1,setup-(RD_TRI_CALL+5));
        uint32_t column=raster_word(RD_COLUMN);
        g_edx=setup-(RD_POLY_CALL+5);
        raster_put(RD_POLY_CALL+1,g_edx);
        g_ecx=edge-(RD_EDGE_JUMP+5);
        uint32_t span=raster_word(row+8+column);
        raster_put(RD_EDGE_JUMP+1,g_ecx);
        raster_compare(span,RD_SPAN_JUMP+5);
        g_eax=span-(RD_SPAN_JUMP+5);
        g_ebx=raster_pop();
        raster_put(RD_SPAN_JUMP+1,g_eax);
    }
    rd_leave(0x45b2fb);
}

static void rd_finish_wrapper(uint32_t resume) {
    g_ebp=raster_pop();
    g_edi=raster_pop();
    g_esi=raster_pop();
    g_ebx=raster_pop();
    rd_control(resume+4,RD_SAVED);
    rd_leave(resume+10);
}
static void rd_draw(uint32_t call) {
    raster_store(RD_SAVED,g_fpu_cw,2);
    RASTER_FP(0,0,0);
    raster_push(g_ebx);
    raster_push(g_esi);
    raster_push(g_edi);
    raster_push(g_ebp);
    g_ecx=call==RD_TRI_CALL?3:raster_slot(g_esp+20);
    g_esi=raster_slot(g_esp+(call==RD_TRI_CALL?20:24));
    rd_indirect(call);
    rd_finish_wrapper(call+5);
}
void fc_guest_rastertriangle(void) { rd_draw(RD_TRI_CALL); }
void fc_guest_resume_rastertriangle_0(void) { rd_finish_wrapper(RD_TRI_CALL+5); }
void fc_guest_rasterpolygon(void) { rd_draw(RD_POLY_CALL); }
void fc_guest_resume_rasterpolygon_0(void) { rd_finish_wrapper(RD_POLY_CALL+5); }

void fc_guest_rasterbounds(void) {
    raster_push(g_esi);
    g_edi=RD_BOX;
    uint32_t x=raster_word(g_esi);
    uint32_t y=raster_word(g_esi+FC_RASTER_Y);
    raster_put(RD_BOX,x);
    raster_put(RD_BOX+4,y);
    raster_put(RD_BOX+8,x);
    raster_put(RD_BOX+12,y);
    /* Tied extrema are stores too. Preserve the final X and Y in the
       registers if an early clip test rejects the box. */
    for (uint32_t i=1;i<g_ecx;i++) {
        g_esi+=FC_RASTER_VERTEX_BYTES;
        g_ebx=raster_word(g_esi);
        g_edx=raster_word(g_esi+FC_RASTER_Y);
        if ((int32_t)g_ebx<=(int32_t)raster_word(RD_BOX)) raster_put(RD_BOX,g_ebx);
        if ((int32_t)g_edx<=(int32_t)raster_word(RD_BOX+4)) raster_put(RD_BOX+4,g_edx);
        if ((int32_t)g_ebx>=(int32_t)raster_word(RD_BOX+8)) raster_put(RD_BOX+8,g_ebx);
        if ((int32_t)g_edx>=(int32_t)raster_word(RD_BOX+12)) raster_put(RD_BOX+12,g_edx);
    }
    g_esi=raster_pop();
    g_eax=raster_word(RD_BOX);
    if ((int32_t)g_eax>(int32_t)raster_word(RD_CLIP+8)) goto reject;
    g_ebx=raster_word(RD_BOX+4);
    if ((int32_t)g_ebx>(int32_t)raster_word(RD_CLIP+12)) goto reject;
    g_edx=raster_word(RD_BOX+8);
    if ((int32_t)g_edx<(int32_t)raster_word(RD_CLIP)) goto reject;
    g_ebp=raster_word(RD_BOX+12);
    if ((int32_t)g_ebp<(int32_t)raster_word(RD_CLIP+4)) goto reject;
    if (g_eax==g_edx || g_ebx==g_ebp) goto reject;
    raster_compare(g_ebx,g_ebp);
    g_eax=UINT32_MAX;
    rd_leave(0x45b658);
    return;
reject:
    g_eax=0;
    raster_test(0);
    rd_leave(0x45b65b);
}

#include "native_rasterdispatch.h"

/* Match the tested preview's double intermediates. Keep the original PC
   precision in the independent fixtures. Both paths use the guest's
   rounding direction at integer stores and restore its control word. */
#ifndef FC_RASTERDISPATCH_GRADIENT64
#define FC_RASTERDISPATCH_GRADIENT64 1
#endif
#ifndef FC_RASTERDISPATCH_EDGE64
#define FC_RASTERDISPATCH_EDGE64 1
#endif
static inline double rd_precision(double value) {
#if FC_RASTERDISPATCH_GRADIENT64
    if (g_fpu_cw==0x0c7f) return value;
#endif
#if FC_RASTERDISPATCH_EDGE64
    if (g_fpu_cw==0x007f) return value;
#endif
    return fc_rasterdispatch_precision(value,g_fpu_cw);
}
static inline void rd_result(unsigned slot,double value,int pop,uint32_t source) {
    raster_st(slot)=rd_precision(value);
    if (pop) raster_fp_pop();
    RASTER_FP(source,0,0);
    (void)source;
}
static inline void rd_real(uint32_t address) {
    raster_fp_push(raster_slope(address));
    RASTER_FP(address,0,0);
}
static inline void rd_signed_level(uint32_t address) {
    raster_load_int(address,(uint32_t)(int16_t)raster_half(address));
}
static inline void rd_integer_store(uint32_t dest) {
    raster_put(dest,fc_raster_integer(raster_st(0),g_fpu_cw));
    raster_fp_pop();
    RASTER_FP(dest,0,0);
}
static inline void rd_slope_store(uint32_t dest) {
    float value=(float)raster_st(0);
    uint32_t bits;
    memcpy(&bits,&value,sizeof bits);
    raster_put(dest,bits);
    raster_fp_pop();
    RASTER_FP(dest,0,0);
}
static inline void rd_discard(uint32_t pc) {
    raster_fp_pop();
    RASTER_FP(0,pc,discarded);
    (void)pc;
}

/* The determinant dxR * dyL - dxL * dyR is twice the signed area.
   Keep its reciprocal, dyL and dyR on the floating stack for all six
   horizontal derivatives. The four differences remain in guest scratch. */
static void rd_inverse_determinant(uint32_t top,uint32_t left,uint32_t right) {
    uint32_t x0=raster_word(top);
    uint32_t xr=raster_word(right);
    uint32_t yl=raster_word(left+FC_RASTER_Y);
    raster_push(xr-x0);
    uint32_t y0=raster_word(top+FC_RASTER_Y);
    uint32_t xl=raster_word(left);
    raster_push(yl-y0);
    x0=raster_word(top);
    uint32_t yr=raster_word(right+FC_RASTER_Y);
    raster_push(xl-x0);
    g_ecx=raster_word(top+FC_RASTER_Y);
    g_edx=yr-g_ecx;
    raster_push(g_edx);
    for (unsigned i=4;i;i--) {
        uint32_t slot=g_esp+4*(i-1);
        raster_load_int(slot,raster_slot(slot));
    }
    raster_swap(3);
    rd_result(0,raster_st(0)*raster_st(2),0,0);
    raster_swap(1);
    rd_result(0,raster_st(0)*raster_st(3),0,0);
    rd_add_flags(g_esp,16);
    g_esp+=16;
    rd_result(1,raster_st(1)-raster_st(0),1,0);
    rd_real(RD_ONE);
    rd_result(1,raster_st(0)/raster_st(1),1,0);
}

/* U and V are scaled texture coordinates. Each difference re-reads the
   top coordinate after loading its neighbour. Levels use signed integers. */
static void rd_uv_differences(uint32_t top,uint32_t off) {
    rd_real(g_ebx+off);
    rd_result(0,raster_st(0)-raster_slope(top+off),0,top+off);
    rd_real(g_eax+off);
    rd_result(0,raster_st(0)-raster_slope(top+off),0,top+off);
}

static void rd_level_differences(uint32_t top,uint32_t off) {
    rd_signed_level(g_ebx+off);
    rd_signed_level(top+off);
    rd_signed_level(g_eax+off);
    raster_swap(2);
    rd_result(0,raster_st(0)-raster_st(1),0,0);
    raster_swap(2);
    rd_result(1,raster_st(0)-raster_st(1),1,0);
}

static void rd_horizontal_step(unsigned lane) {
    /* (deltaRight * dyL - deltaLeft * dyR) / determinant. Round after
       each product, the subtraction and the reciprocal multiplication. */
    rd_result(0,raster_st(0)*raster_st(4),0,0);
    raster_swap(1);
    rd_result(0,raster_st(0)*raster_st(3),0,0);
    rd_result(1,raster_st(0)-raster_st(1),1,0);
    rd_result(0,raster_st(0)*raster_st(1),0,0);
    rd_integer_store(RD_DX+4*lane);
}

static void rd_gradients(void) {
    const uint32_t top=g_edi;
    g_eax=raster_word(RD_LEFT_VERTEX);
    g_ebx=raster_word(RD_RIGHT_VERTEX);
    rd_control(0x45b7d7,RD_CHOP);
    rd_inverse_determinant(top,g_eax,g_ebx);
    for (unsigned uv=0;uv<2;uv++) {
        rd_uv_differences(top,FC_RASTER_U+4*uv);
        rd_horizontal_step(uv);
    }
    /* Only the four light components need the scaled reciprocal. */
    rd_result(0,raster_st(0)*raster_slope(RD_SCALE),0,RD_SCALE);
    for (unsigned channel=0;channel<4;channel++) {
        rd_level_differences(top,FC_RASTER_LEVEL+2*channel);
        rd_horizontal_step(2+channel);
    }
    rd_discard(0x45b8e3);
    rd_discard(0x45b8e5);
    rd_discard(0x45b8e7);
    rd_control(0x45b8e9,RD_NEAREST);
}

/* Each packed pair holds two 16-bit levels. Rates use only their
   low bytes. Delay the second store until the next pair has been read,
   and carry the last (blue) difference past the read of the next X. */
static uint32_t rd_level_deltas(uint32_t start,uint32_t end,uint32_t out) {
    uint32_t previous=0;
    for (unsigned i=0;i<2;i++) {
        uint32_t off=FC_RASTER_LEVEL+i*4;
        uint32_t hi=raster_word(end+off);
        uint32_t lo=raster_word(start+off);
        if (i) raster_put(out+FC_EDGE_DRED,previous);
        uint32_t delta=((hi&255u)-(lo&255u))<<8;
        lo=raster_word(start+off);
        hi=raster_word(end+off);
        raster_put(out+FC_EDGE_DLEVEL+i*8,delta);
        previous=((hi>>8)&0xff00u)-((lo>>8)&0xff00u);
    }
    return previous;
}

/* Initial values, unlike the rates, keep the full unsigned levels. */
static void rd_left_starts(uint32_t start,uint32_t out) {
    uint32_t level=raster_half(start+FC_RASTER_LEVEL);
    uint32_t red=raster_half(start+FC_RASTER_RED);
    raster_put(out+FC_EDGE_LEVEL,level<<8);
    raster_put(out+FC_EDGE_RED,red<<8);
    uint32_t green=raster_half(start+FC_RASTER_GREEN);
    uint32_t blue=raster_half(start+FC_RASTER_BLUE);
    rd_real(start+FC_RASTER_U);
    rd_real(start+FC_RASTER_V);
    raster_put(out+FC_EDGE_GREEN,green<<8);
    raster_put(out+FC_EDGE_BLUE,blue<<8);
    rd_integer_store(out+FC_EDGE_V);
    rd_integer_store(out+FC_EDGE_U);
}

static void rd_left_rates(uint32_t out) {
    /* The stack starts with 1/height, delta U and delta V. Scale U,
       then push five integer differences, filling all eight slots.
       V, X and the four levels reuse the reciprocal. */
    rd_result(1,raster_st(1)*raster_st(0),0,0);
    raster_edge_start(out+FC_EDGE_DX);
    for (unsigned offset=FC_EDGE_DLEVEL;offset<=FC_EDGE_DBLUE;offset+=4) raster_edge_start(out+offset);
    raster_swap(4);
    static const unsigned offsets[]={FC_EDGE_DU,FC_EDGE_DX,FC_EDGE_DGREEN,FC_EDGE_DRED,FC_EDGE_DLEVEL};
    for (unsigned j=0;j<5;j++) {
        unsigned depth=5-j;
        rd_result(0,raster_st(0)*raster_st(depth),0,0);
        raster_swap(depth+1);
        if (j==1) rd_slope_store(out+FC_EDGE_DX);
        else rd_integer_store(out+offsets[j]);
    }
    rd_result(2,raster_st(2)*raster_st(0),1,0);
    rd_integer_store(out+FC_EDGE_DBLUE);
    rd_integer_store(out+FC_EDGE_DV);
}

/* The reciprocal row count and both UV differences stay on the stack
   while the packed level differences and the two X values are read. */
static void rd_left_segment(uint32_t start,uint32_t end,uint32_t height,uint32_t out) {
    raster_put(out,height);
    raster_edge_start(out);
    for (unsigned off=FC_RASTER_U;off<=FC_RASTER_V;off+=4) {
        rd_real(start+off);
        rd_result(0,raster_slope(end+off)-raster_st(0),0,end+off);
    }
    raster_swap(2);
    rd_result(0,raster_slope(RD_ONE)/raster_st(0),0,RD_ONE);

    uint32_t blue=rd_level_deltas(start,end,out);
    uint32_t x1=raster_word(end);
    g_ebp=blue;
    raster_put(out+FC_EDGE_DBLUE,g_ebp);
    uint32_t x0=raster_word(start);
    raster_put(out+FC_EDGE_X,x0);
    raster_put(out+FC_EDGE_DX,x1-x0);

    rd_left_starts(start,out);
    rd_left_rates(out);
}

static uint32_t rd_height(uint32_t start,uint32_t end) {
    uint32_t y=raster_word(start+FC_RASTER_Y);
    return raster_word(end+FC_RASTER_Y)-y;
}
static void rd_left_edges(void) {
    uint32_t start=g_edi,end=g_eax,out=RD_LEFT;
    uint32_t dy=rd_height(start,end);
    if (dy) {
        rd_left_segment(start,end,dy,out);
        out+=FC_LEFT_BYTES;
    }
    uint32_t other=raster_word(RD_RIGHT_VERTEX);
    if (end!=other) {
        dy=rd_height(end,other);
        if ((int32_t)dy>0) {
            rd_left_segment(end,other,dy,out);
            out+=FC_LEFT_BYTES;
            (void)raster_word(RD_RIGHT_VERTEX);
        }
    }
    raster_put(out,UINT32_MAX);
}

/* Right segments hold only the count, initial X and a floating slope.
   The bottom entry is a sentinel. The final row pointer is modular in
   guest address space, including for negative starting Y. */
static void rd_right_edges(void) {
    uint32_t top=raster_pop();
    uint32_t end=raster_word(RD_RIGHT_VERTEX);
    g_ebx=RD_RIGHT;
    g_edx=top;
    g_edi=end;
    uint32_t height=rd_height(top,end);
    if (!height) {
        end=raster_word(RD_LEFT_VERTEX);
        height=rd_height(g_edi,end);
        g_edx=g_edi;
        g_edi=end;
    }
    while ((int32_t)height>0) {
        raster_put(g_ebx,height);
        raster_edge_start(g_ebx);
        uint32_t x1=raster_word(g_edi);
        uint32_t x0=raster_word(g_edx);
        raster_put(g_ebx+FC_EDGE_X,x0);
        raster_put(g_ebx+FC_EDGE_DX,x1-x0);
        raster_edge_start(g_ebx+FC_EDGE_DX);
        rd_result(1,raster_st(0)/raster_st(1),1,0);
        g_ebx+=FC_RIGHT_BYTES;
        end=raster_word(RD_LEFT_VERTEX);
        g_edx=raster_word(g_edi+FC_RASTER_Y);
        g_ecx=raster_word(end+FC_RASTER_Y);
        rd_slope_store(g_ebx-4);
        if (end==g_edi) break;
        height=g_ecx-g_edx;
        g_edx=g_edi;
        g_edi=end;
    }
    g_ecx=UINT32_MAX;
    g_edi=raster_pop();
    raster_put(RD_ROW_Y,g_edi);
    raster_put(g_ebx,g_ecx);
    g_eax=raster_word(RD_FRAME);
    g_edi*=raster_word(RD_PITCH);
    rd_add_flags(g_edi,g_eax);
    g_edi+=g_eax;
    rd_tail(RD_SPAN_JUMP);
}

static void rd_triangle_edges(void) {
    rd_gradients();
    rd_left_edges();
    rd_right_edges();
}

/* EDI is the first minimum's index. The orientation table maps its two
   neighbors into byte offsets from the current three-vertex window. */
static void rd_rotate(void) {
    uint32_t order=raster_word(RD_ORDER);
    uint32_t key=2*g_edi+order;
    raster_push(g_edx);
    g_ebx=g_ebp+raster_byte(RD_NEIGHBOURS+2*key);
    g_ecx=g_ebp+raster_byte(RD_NEIGHBOURS+2*key+1);
    uint32_t offset=(key&~1u)<<4;
    rd_add_flags(offset,g_ebp);
    g_edi=g_ebp+offset;
    raster_put(RD_LEFT_VERTEX,g_ebx);
    raster_put(RD_RIGHT_VERTEX,g_ecx);
    raster_push(g_edi);
    rd_tail(RD_EDGE_JUMP);
}

static void rd_triangle(void) {
    g_ebp=g_esi;
    g_eax=raster_word(g_esi+FC_RASTER_Y);
    g_ebx=raster_word(g_esi+FC_RASTER_VERTEX_BYTES+FC_RASTER_Y);
    g_ecx=raster_word(g_esi+2*FC_RASTER_VERTEX_BYTES+FC_RASTER_Y);
    if (g_eax==g_ebx && g_eax==g_ecx) {
        raster_compare(g_eax,g_ecx);
        rd_leave(0x45b7cb);
        return;
    }
    g_edi=fc_rasterdispatch_top(g_eax,g_ebx,g_ecx);
    g_edx=g_edi==0?g_eax:g_edi==1?g_ebx:g_ecx;
    rd_rotate();
}

/* An inner call can overwrite every live register. Recover the pointer
   and count from the guest frame. The anchor copy is visible to the
   caller and precedes the slide to the next three-vertex window. */
static void rd_advance_fan(void) {
    g_esi=raster_pop();
    g_ecx=raster_pop();
    for (unsigned off=0;off<FC_RASTER_VERTEX_BYTES;off+=16) {
        uint32_t src=g_esi+off;
        uint32_t next=src+FC_RASTER_VERTEX_BYTES;
        g_eax=raster_word(src);
        g_ebx=raster_word(src+4);
        g_edx=raster_word(src+8);
        g_ebp=raster_word(src+12);
        raster_put(next,g_eax);
        raster_put(next+4,g_ebx);
        raster_put(next+8,g_edx);
        raster_put(next+12,g_ebp);
    }
    g_esi+=FC_RASTER_VERTEX_BYTES;
    --g_ecx;
}
static void rd_fan(void) {
    while (g_ecx>3) {
        raster_compare(g_ecx,3);
        raster_push(g_ecx);
        raster_push(g_esi);
        rd_call(0x45b69e,0x45b6db,FC_ENTRY(fc_guest_resume_rastersetup_13));
        rd_advance_fan();
    }
    rd_triangle();
}
static void rd_visible_fan(void) {
    rd_control(0x45b688,RD_NEAREST);
    rd_call(0x45b68e,0x45b5da,FC_ENTRY(fc_guest_rasterbounds));
    raster_test(g_eax);
    if (!g_eax) {
        rd_leave(0x45b6da);
        return;
    }
    rd_fan();
}

typedef struct {
    uint32_t first_map,first_low,last_map,last_low,high;
    uint32_t blue[2],green[2],red[2];
} RenderFields;
/* The first pair can belong to either CPU column. Both columns receive
   live addresses, even on a draw that only enters the primary span. */
static const RenderFields rd_fields[]={
    [2]={0x45bdd5,0x45bded,0,0x45bbdd,0x45bbe7,{0,0},{0,0},{0,0}},
    [3]={0x45c267,0x45c27f,0x45bffc,0x45c00d,0x45c017,{0,0},{0,0},{0,0}},
    [4]={0x45c75c,0x45c774,0x45c4d4,0x45c4e5,0x45c4ec,{0,0},{0,0},{0,0}},
    [5]={0x45cc67,0x45cc7f,0x45c9e6,0x45c9f7,0x45c9fe,{0,0},{0,0},{0,0}},
    [6]={0x45cef7,0x45cf08,0x45d193,0x45d1ab,0x45cf0f,
         {0x45cf2d,0x45d1bc},{0x45cf55,0x45d1e2},{0x45cf5b,0x45d208}},
    [7]={0x45d6d3,0x45d6eb,0x45d440,0x45d451,0x45d458,
         {0x45d473,0x45d6fc},{0x45d49b,0x45d71f},{0x45d4a1,0x45d742}},
    [8]={0x45ed0d,0x45ed2b,0x45ea5f,0x45ea6f,0x45ea79,{0,0},{0,0},{0,0}},
    [9]={0x45f2c5,0x45f2e3,0x45efbe,0x45efd0,0x45efda,{0,0},{0,0},{0,0}},
    [10]={0x45f8d7,0x45f8f5,0x45f5bb,0x45f5d5,0x45f5dd,{0,0},{0,0},{0,0}},
    [11]={0,0,0x45fbe9,0x45fc03,0x45fc0b,{0,0},{0,0},{0,0}},
    [12]={0x45de91,0x45dea4,0x45da78,0x45da8b,0,{0,0},{0,0},{0,0}},
    [13]={0x45e6d5,0x45e6f6,0x45e27d,0x45e292,0,{0,0},{0,0},{0,0}}
};

static void rd_gain_rows(const RenderFields *f,unsigned mask) {
    uint32_t blue=(raster_byte(g_esi+FC_RASTER_BLUE)&mask)<<5;
    raster_put(f->high,g_eax);
    uint32_t green=(raster_byte(g_esi+FC_RASTER_GREEN)&mask)<<5;
    raster_put(f->blue[0],RD_MULTIPLY+blue);
    raster_put(f->blue[1],RD_MULTIPLY+blue);
    uint32_t red=(raster_byte(g_esi+FC_RASTER_RED)&mask)<<5;
    g_eax=RD_MULTIPLY+green;
    raster_put(f->green[0],g_eax);
    raster_put(f->green[1],g_eax);
    rd_add_flags(red,RD_MULTIPLY);
    g_ebx=RD_MULTIPLY+red;
    raster_put(f->red[0],g_ebx);
    raster_put(f->red[1],g_ebx);
}
static void rd_textured(unsigned mode) {
    const RenderFields *f=rd_fields+mode;
    g_eax=raster_word(FC_RASTER_PALETTE);
    g_ebx=raster_word(FC_RASTER_PIXELS);
    if (mode==3) raster_put(f->last_low,g_eax);
    if (f->first_map) {
        raster_put(f->first_map,g_ebx);
        raster_put(f->first_low,g_eax);
    }
    if (f->blue[0]) raster_put(f->last_map,g_ebx);
    if (mode!=3) raster_put(f->last_low,g_eax);
    if (f->high) {
        g_flag_k=FK_INC;
        g_flag_a=g_eax;
        g_flag_b=1;
        ++g_eax;
    }
    if (f->blue[0]) rd_gain_rows(f,mode==6?31u:63u);
    else {
        if (f->last_map) raster_put(f->last_map,g_ebx);
        if (f->high) raster_put(f->high,g_eax);
    }
    rd_visible_fan();
}

void fc_guest_rastersetup(void) { rd_textured(2); }
void fc_guest_resume_rastersetup_0(void) { rd_textured(3); }
void fc_guest_resume_rastersetup_1(void) { rd_textured(4); }
void fc_guest_resume_rastersetup_2(void) { rd_textured(5); }
void fc_guest_resume_rastersetup_3(void) { rd_textured(6); }
void fc_guest_resume_rastersetup_4(void) { rd_textured(7); }
void fc_guest_resume_rastersetup_5(void) { rd_textured(8); }
void fc_guest_resume_rastersetup_6(void) { rd_textured(9); }
void fc_guest_resume_rastersetup_7(void) { rd_textured(10); }
void fc_guest_resume_rastersetup_8(void) { rd_textured(11); }
void fc_guest_resume_rastersetup_9(void) { rd_textured(12); }
void fc_guest_resume_rastersetup_10(void) { rd_textured(13); }
void fc_guest_resume_rastersetup_11(void) { rd_visible_fan(); }
void fc_guest_resume_rastersetup_12(void) { rd_fan(); }
void fc_guest_resume_rastersetup_13(void) { rd_triangle(); }
void fc_guest_resume_rastersetup_14(void) { rd_rotate(); }
void fc_guest_resume_rastersetup_15(void) { rd_right_edges(); }
void fc_guest_resume_rastersetup_16(void) { rd_leave(0x45b7cb); }
void fc_guest_resume_rastersetup_17(void) { rd_triangle_edges(); }
