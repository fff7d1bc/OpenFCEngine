/* Dominant-axis line walker, including the single-pixel steep case.
   The final endpoint is otherwise excluded in both orientations. */
#include "rewrite_spansvc_frame.h"
#include "math/native_integer.h"

static inline uint32_t line_plot(uint32_t dst,uint32_t colour,int add,unsigned wide) {
    if (add) colour=fc_span_change(span_half(dst),fc_span_unpack(colour,wide),0,wide);
    span_pixel(dst,colour);
    return colour;
}

void fc_guest_drawline(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_edi;
    uint32_t command=MEM32(sp+4),start=MEM32(sp+8),y=MEM32(sp+12),bottom=MEM32(sp+16);
    unsigned add=(span_byte(command+4)&8) && span_byte(command+6)==2;
    unsigned wide=span_byte(SPAN_WIDE)!=0;
    uint32_t red=span_byte(command+25)>>2;
    uint32_t green=span_byte(command+26)>>2;
    uint32_t blue=span_byte(command+27)>>2;
    uint32_t colour=fc_span_pack(fc_span_limit(fc_span_rgb(red,green,blue)),wide);
    uint32_t row=span_word(SPAN_FRAME);
    row+=y*span_word(SPAN_PITCH);
    uint32_t x=span_i16(command+40+4*start);
    uint32_t last=span_i16(command+40+4*((start-1)&1));
    uint32_t sign=(int32_t)x<(int32_t)last?1u:UINT32_MAX;
    uint32_t length=(last-x)*sign,height=bottom-y;
    MEM32(sp-12)=add;
    MEM32(sp-8)=height;
    MEM32(sp+8)=last;
    uint32_t table=span_word(SPAN_INV);
    if ((int32_t)length<=(int32_t)height) {
        uint32_t factor=span_word(table+4*(height+1));
        uint32_t step=fc_span_slope(last-x+1,factor);
        uint32_t cursor=x<<16,result,pitch;
        if (add) wide=span_byte(SPAN_WIDE)!=0;
        MEM32(sp+4)=step;
        MEM32(sp+12)=add?fc_span_separate(colour,wide):factor;
        do {
            result=line_plot(row+2*fc_asr32(cursor,16),colour,add,wide);
            pitch=span_word(SPAN_PITCH);
            cursor+=step;
            row+=pitch;
            ++y;
        } while ((int32_t)y<(int32_t)bottom);
        player_sub(y,bottom);
        if (add) {
            uint32_t lanes=fc_span_separate(result,wide);
            g_eax=bottom;
            g_ecx=wide?lanes>>16:lanes|(lanes>>15);
            g_edx=pitch;
        } else {
            g_eax=step;
            g_ecx=colour;
            g_edx=bottom;
        }
    } else {
        uint32_t factor=span_word(table+4*(length+1));
        uint32_t step=fc_span_slope(height+1,factor);
        uint32_t p=row+2*x,cursor=y<<16;
        MEM32(sp+4)=step;
        MEM32(sp+16)=sign;
        if (add) {
            wide=span_byte(SPAN_WIDE)!=0;
            MEM32(sp-12)=2*sign;
        }
        do {
            line_plot(p,colour,add,wide);
            cursor+=step;
            p+=2*sign;
            uint32_t target=fc_asr32(cursor,16);
            if (target!=y) {
                uint32_t direction=(int32_t)target>(int32_t)y?1u:UINT32_MAX;
                p+=direction*span_word(SPAN_PITCH);
                y+=direction;
            }
            x+=sign;
            MEM32(sp+12)=x;
        } while (x!=last);
        player_sub(x,last);
        g_eax=last;
        g_ecx=add?last:colour;
        g_edx=cursor;
    }
    g_esp=sp+4;
}
