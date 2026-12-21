/* Indexed, unblended texture spans. Unlike the other primary texture modes,
   the sampler advances two 16.16 lanes independently. Every positive span
   applies the left+1 correction, including an unclipped span. */
#define FC_DISPATCH_MODE2 1
#include "rewrite_rasterdispatch.h"
#include "rewrite_rastersvc_frame.h"
#include "rewrite_raster_layout.h"

enum {
    M2_CLIP=0x48c980, M2_LEFT=0x48c9b0, M2_RIGHT=0x48cc80,
    M2_Y=0x48ccb4, M2_DX=0x48ccb8,
    M2_FRAME=0x511dc4, M2_PITCH=0x511f98,
    M2_U_FRACTION=0x45bbc3, M2_U_WHOLE=0x45bbc9, M2_V_FRACTION=0x45bbcc,
    M2_V_WHOLE=0x45bbd2, M2_LOW=0x45bbdd, M2_HIGH=0x45bbe7
};
typedef enum { M2_START,M2_ROW,M2_TRANSPARENT,M2_SAMPLE,M2_CLOSE } Mode2Point;

static void mode2_steps(void) {
    uint32_t dv=raster_word(M2_DX+4);
    uint32_t du=raster_word(M2_DX);
    g_ecx=raster_word(M2_DX+4)>>16;
    uint32_t whole_u=raster_word(M2_DX)>>16;
    raster_put(M2_V_FRACTION,dv<<16);
    raster_put(M2_U_FRACTION,du<<16);
    raster_store(M2_U_WHOLE,whole_u,1);
    raster_store(M2_V_WHOLE,g_ecx,1);
}

static void mode2_next_right(uint32_t discard) {
    g_edx+=FC_RIGHT_BYTES;
    raster_edge_start(g_edx+FC_EDGE_X);
    raster_swap(2);
    raster_discard(discard);
}
static void mode2_left_uv(void) {
    g_esi=raster_word(g_ebx+FC_EDGE_U);
    g_ebp=raster_word(g_ebx+FC_EDGE_V);
}

/* Clip the two segments independently. A skipped segment retains its
   count. The surviving height is written back on each side. */
static int mode2_crop(uint32_t skip) {
    g_esi=g_eax=skip;
    uint32_t count=raster_word(g_edx);
    if ((int32_t)count<=(int32_t)skip) {
        g_eax-=raster_word(g_edx);
        mode2_next_right(0x45bab2);
        count=raster_word(g_edx);
    }
    g_ecx=count-g_eax;
    if ((int32_t)count<=(int32_t)g_eax) {
        raster_compare(count,g_eax);
        return 0;
    }
    raster_put(g_edx,g_ecx);
    raster_push(g_eax);
    raster_load_int(g_esp,raster_slot(g_esp));
    g_eax=raster_pop();
    raster_edge_skip(g_edx);

    count=raster_word(g_ebx);
    if ((int32_t)count<=(int32_t)g_esi) {
        raster_discard(0x45bad0);
        g_esi-=raster_word(g_ebx);
        g_ebx+=FC_LEFT_BYTES;
        raster_edge_start(g_ebx+FC_EDGE_X);
        count=raster_word(g_ebx);
    }
    g_ecx=count-g_esi;
    if ((int32_t)count<=(int32_t)g_esi) {
        raster_compare(count,g_esi);
        return 0;
    }
    raster_put(g_ebx,g_ecx);
    raster_push(g_esi);
    raster_load_int(g_esp,raster_slot(g_esp));
    raster_fp_dup();
    raster_edge_skip(g_ebx);
    raster_interpolate_uv(g_ebx+FC_EDGE_DU,1);
    raster_discard(0x45bb0d);
    g_eax=raster_pop();
    g_edi=raster_word(M2_FRAME);
    raster_put(M2_Y,0);
    return 1;
}

static int mode2_open_row(void) {
    raster_push(g_esi);
    raster_push(g_ebp);
    raster_push(g_ebx);
    raster_push(g_edx);
    raster_push(g_edi);
    raster_push(g_eax);
    raster_round(0);
    uint32_t left=raster_slot(g_esp);
    raster_swap(1);
    raster_round(0);
    uint32_t right=raster_slot(g_esp);
    if ((int32_t)right<=(int32_t)raster_word(M2_CLIP)) return 0;
    if ((int32_t)right>=(int32_t)raster_word(M2_CLIP+8))
        right=raster_word(M2_CLIP+8);
    if ((int32_t)left<(int32_t)raster_word(M2_CLIP)) left=raster_word(M2_CLIP);
    if ((int32_t)right<=(int32_t)left) return 0;

    raster_push(left+1);
    raster_load_int(g_esp,raster_slot(g_esp));
    raster_fp_result(raster_st(0)-raster_st(2),0);
    raster_interpolate_uv(M2_DX,0);
    (void)raster_pop();
    raster_discard(0x45bb94);

    g_ebx=((g_esi>>16)&255u)|((g_ebp>>8)&0xff00u);
    g_edx=g_esi<<16;
    g_esi=raster_word(FC_RASTER_PIXELS);
    g_ebp<<=16;
    g_edi+=right*2;
    g_ecx=left-right;
    return 1;
}

static void mode2_pixels(void) {
    uint32_t du=MEM8(M2_U_WHOLE),dv=MEM8(M2_V_WHOLE);
    uint32_t step_u=raster_literal(M2_U_FRACTION),step_v=raster_literal(M2_V_FRACTION);
    uint32_t index=g_ebx,u=g_edx,v=g_ebp;
    for (uint32_t offset=g_ecx;offset;offset++) {
        uint32_t dest=g_edi+2*offset;
        RASTER_PREVIOUS(dest);
        uint32_t texel=raster_byte(g_esi+index);
        uint32_t u_sum=u+step_u,v_sum=v+step_v;
        uint32_t next_u=(index+du+(u_sum<u))&255u;
        uint32_t next_v=((index>>8)+dv+(v_sum<v))&255u;
        uint32_t next=next_u|(next_v<<8);
        /* The pixel low byte is read even for zero texels. The last
           byte read into DL remains part of the U phase on the next step. */
        uint32_t old=raster_byte(dest),retained=old,source=0;
        if (texel) {
            uint32_t low=raster_byte(raster_literal(M2_LOW)+2*texel);
            raster_store(dest,low,1);
            retained=raster_byte(raster_literal(M2_HIGH)+2*texel);
            raster_store(dest+1,retained,1);
            source=low|(retained<<8);
        }
        uint32_t phase=(u_sum&~255u)|retained;
        /* Mode 2 has its own 26-word receipt layout. The common transport
           carries the index in its first UV slot and both add results. */
        RASTER_CAPTURE(dest,index,u,v,du,dv,step_u,step_v,texel,texel,
                       source,previous,texel?source:previous,next,phase,v_sum,
                       (u_sum<u)|((v_sum<v)<<1),!!texel,2,RASTER_WIDE,
                       u_sum,v_sum,retained,old);
        (void)source;
        index=next;
        u=phase;
        v=v_sum;
    }
}

static void mode2_close_row(void) {
    g_eax=raster_pop();
    g_edi=raster_pop();
    g_edx=raster_pop();
    g_ebx=raster_pop();
    raster_edge_step(g_edx);
    raster_swap(1);
    raster_edge_step(g_ebx);
    g_ebp=raster_pop();
    g_esi=raster_pop();
    g_esi+=raster_word(g_ebx+FC_EDGE_DU);
    g_ecx=raster_word(g_ebx+FC_EDGE_DV);
    g_ebp+=g_ecx;
    g_eax=raster_word(M2_Y)+1;
    raster_put(M2_Y,g_eax);
}

static void mode2_draw(Mode2Point point) {
    uint32_t bottom,top,old,pitch;
    unsigned carry;
    switch (point) {
    case M2_START: break;
    case M2_ROW: goto row;
    case M2_TRANSPARENT:
        if (!++g_ecx) goto close;
        goto sample;
    case M2_SAMPLE: goto sample;
    case M2_CLOSE: goto close;
    }
    mode2_steps();
    g_edx=M2_RIGHT;
    g_ebx=M2_LEFT;
    raster_edge_start(g_edx+FC_EDGE_X);
    raster_edge_start(g_ebx+FC_EDGE_X);
    g_eax=raster_word(M2_Y);
    bottom=raster_word(M2_CLIP+12);
    if ((int32_t)g_eax>=(int32_t)bottom) {
        raster_compare(g_eax,bottom);
        goto finish;
    }
    top=raster_word(M2_CLIP+4);
    if ((int32_t)g_eax<(int32_t)top) {
        if (!mode2_crop(top-g_eax)) goto finish;
    } else {
        g_eax-=top;
        mode2_left_uv();
    }
row:
    if (!mode2_open_row()) goto close;
sample:
    mode2_pixels();
close:
    mode2_close_row();
    bottom=raster_word(M2_CLIP+12);
    if ((int32_t)g_eax>=(int32_t)bottom) {
        raster_compare(g_eax,bottom);
        goto finish;
    }
    pitch=raster_word(M2_PITCH);
    g_ecx=raster_word(g_ebx)-1;
    carry=g_edi+pitch<g_edi;
    g_edi+=pitch;
    raster_put(g_ebx,g_ecx);
    old=raster_word(g_edx);
    g_eax=old-1;
    raster_put(g_edx,g_eax);
    if (g_ecx) {
        if (g_eax) goto row;
        mode2_next_right(0x45bc3b);
        g_eax=raster_word(g_edx);
        raster_test(g_eax);
        if ((int32_t)g_eax>0) goto row;
        raster_discard(0x45bc4b);
        raster_discard(0x45bc4d);
        RASTER_RETURN(0x45bc4f);
        (void)raster_pop();
        return;
    }
    if (!g_eax) {
        raster_dec(old,carry);
        goto finish;
    }
    raster_discard(0x45bc57);
    g_ebx+=FC_LEFT_BYTES;
    raster_edge_start(g_ebx+FC_EDGE_X);
    mode2_left_uv();
    g_eax=raster_word(g_ebx);
    raster_test(g_eax);
    if ((int32_t)g_eax>0) goto row;
finish:
    raster_discard(0x45bc6f);
    raster_discard(0x45bc71);
    RASTER_RETURN(0x45bc73);
    (void)raster_pop();
}
void fc_guest_rastermode2(void) { mode2_draw(M2_START); }
void fc_guest_resume_rastermode2_0(void) { mode2_draw(M2_ROW); }
void fc_guest_resume_rastermode2_1(void) { mode2_draw(M2_TRANSPARENT); }
void fc_guest_resume_rastermode2_2(void) { mode2_draw(M2_SAMPLE); }
void fc_guest_resume_rastermode2_3(void) { mode2_draw(M2_CLOSE); }
