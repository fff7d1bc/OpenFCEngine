/* Indexed software scanlines. The caller supplies command, row destination,
   initial UV coordinates, two increments and a pixel count. */
#include "rewrite_spansvc_frame.h"

static inline uint32_t span_palette_entry(uint32_t p,uint32_t index) {
    return span_half(span_word(p)+2*index);
}
static inline uint32_t span_nibble(uint32_t source,uint32_t u,uint32_t v) {
    return fc_span_index(span_byte(source+fc_span_nibble_addr(u,v)),u);
}
static inline void span_masked_copy(uint32_t dst,uint32_t colour,uint32_t mask) {
    if (colour&mask) colour=fc_span_mix(colour,span_half(dst),1);
    span_pixel(dst,colour);
}
static inline FcSpanRgb span_factors(uint32_t command) {
    uint32_t red=span_byte(command+25);
    uint32_t green=span_byte(command+26);
    uint32_t blue=span_byte(command+27);
    return fc_span_rgb(red>>2,green>>2,blue>>2);
}

void fc_guest_spannibbles(void) {
    uint32_t sp=g_esp;
    span_saved_frame(sp);
    uint32_t command=MEM32(sp+4);
    span_store(SPAN_PAL4,span_word(command+16));
    g_ecx=span_word(command+20);
    span_store(SPAN_TEX4,g_ecx);
    uint32_t mode_enabled=span_byte(command+4)&8;
    uint32_t dst=MEM32(sp+8),u=MEM32(sp+12),v=MEM32(sp+16);
    uint32_t du=MEM32(sp+20),dv=MEM32(sp+24),count=MEM32(sp+28);
    if (!mode_enabled) {
        /* The opaque nibble path advances before the first write.
           These two PUSHAD paths are called only for positive spans. */
        g_edx=du;
        g_eax=dv;
        span_store(SPAN_DU4,du);
        span_store(SPAN_DV4,dv);
        span_full_save(sp,command);
        uint32_t source=span_word(SPAN_TEX4);
        do {
            uint32_t idx=span_nibble(source,u,v);
            u+=span_word(SPAN_DU4);
            v+=span_word(SPAN_DV4);
            dst+=2;
            if (idx) span_pixel(dst,span_palette_entry(SPAN_PAL4,idx));
        } while (--count);
        span_dec(1,dst<2);
        span_leave_frame(sp);
        return;
    }
    uint32_t mode=span_byte(command+6);
    if ((int32_t)count<=0) {
        g_eax=count;
        g_ecx=fc_span_al(g_ecx,mode);
        player_test(count);
        span_leave_frame(sp);
        return;
    }
    do {
        uint32_t idx=span_nibble(span_word(SPAN_TEX4),u,v);
        if (idx) {
            uint32_t colour=span_palette_entry(SPAN_PAL4,idx);
            if (mode==1) span_masked_copy(dst,colour,32);
            else {
                uint32_t bg=span_half(dst);
                FcSpanRgb diff=fc_span_scale(fc_span_unpack(colour,1),span_factors(command),5);
                span_pixel(dst,fc_span_change(bg,diff,mode!=2,1));
            }
        }
        dst+=2;
        u+=du;
        v+=dv;
        if (mode!=1) {
            MEM32(sp+8)=dst;
            MEM32(sp+12)=u;
            MEM32(sp+16)=v;
        }
        MEM32(sp+28)=--count;
    } while (count);
    span_dec(1,mode==1?v<dv:u<du);
    g_eax=mode==1?0:mode==2?dst:u;
    g_ecx=mode==1?dv:0;
    g_edx=mode==1?du:mode==2?v:dst;
    span_leave_frame(sp);
}

void fc_guest_spanbyte(void) {
    uint32_t sp=g_esp;
    span_saved_frame(sp);
    uint32_t command=MEM32(sp+4);
    span_store(SPAN_PAL8,span_word(command+16));
    g_edx=span_word(command+20);
    g_eax=MEM32(sp+20);
    g_ecx=MEM32(sp+24);
    span_store(SPAN_TEX8,g_edx);
    span_store(SPAN_DU8,g_eax);
    span_store(SPAN_DV8,g_ecx);
    span_full_save(sp,g_ebx);
    uint32_t dst=MEM32(sp+8),u=MEM32(sp+12),v=MEM32(sp+16),count=MEM32(sp+28);
    do {
        uint32_t at=span_word(SPAN_TEX8)+fc_span_uv(u,v,0);
        u+=span_word(SPAN_DU8);
        v+=span_word(SPAN_DV8);
        uint32_t idx=span_byte(at);
        if (idx) span_masked_copy(dst,span_palette_entry(SPAN_PAL8,idx),32);
        dst+=2;
    } while (--count);
    span_dec(1,dst<2);
    span_leave_frame(sp);
}

void fc_guest_spanmodulate(void) {
    uint32_t sp=g_esp;
    uint32_t command=MEM32(sp+4);
    uint32_t mask=(span_byte(command+4)&8)<<2;
    uint32_t palette=span_word(command+16);
    uint32_t image=span_word(command+20);
    uint32_t green=span_byte(command+26);
    uint32_t red=span_byte(command+25);
    uint32_t blue=span_byte(command+27);
    MEM32(sp-24)=image;
    MEM32(sp-20)=palette;
    MEM32(sp-16)=green<<14;
    MEM32(sp-12)=blue<<14;
    MEM32(sp-8)=mask;
    MEM32(sp-4)=red<<14;
    g_eax=MEM32(sp+28);
    g_ecx=blue;
    g_edx=red<<14;
    if ((int32_t)g_eax>0) {
        MEM32(sp-28)=g_edi;
        MEM32(sp-32)=g_esi;
        MEM32(sp-36)=g_ebp;
        MEM32(sp-40)=g_ebx;
        uint32_t dst=MEM32(sp+8),u=MEM32(sp+12),v=MEM32(sp+16);
        uint32_t du=MEM32(sp+20),dv=MEM32(sp+24);
        FcSpanRgb light=fc_span_rgb(red,green,blue);
        MEM32(sp+4)=g_eax;
        do {
            uint32_t idx=span_byte(image+fc_span_uv(u,v,1));
            if (idx) {
                uint32_t colour=span_half(palette+2*idx);
                FcSpanRgb scaled=fc_span_scale(fc_span_unpack(colour,1),light,7);
                uint32_t value=fc_span_pack(fc_span_limit(scaled),1);
                if (colour&mask) value=fc_span_mix(value,span_half(dst),1);
                span_pixel(dst,value);
            }
            dst+=2;
            u+=du;
            v+=dv;
            MEM32(sp+4)=--g_eax;
        } while (g_eax);
        g_ecx=dv;
    }
    player_add(sp-24,24);
    g_esp=sp+4;
}
