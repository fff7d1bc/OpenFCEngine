/* Scaled solid rectangles. The signed scale cases deliberately differ
   in rounding and the half-size command preserves one-pixel extents. */
#include "rewrite_spansvc_frame.h"
#include "math/native_integer.h"
enum { BOX_SCALE=0x511e58 };

static inline uint32_t box_fifths(uint32_t n) {
    return (uint32_t)((int32_t)n/5);
}
static inline uint32_t box_seven_fourths(uint32_t n) {
    return 2*n-fc_asr32(n,2);
}
static inline void box_half_mix(uint32_t width,uint32_t height,uint32_t gap) {
    /* The source already has green in its own lane. Preserve the final
       machine result for the narrow zero-width row as well. */
    unsigned wide=span_byte(SPAN_WIDE);
    g_eax=fc_span_al(g_eax,wide);
    do {
        for (int32_t i=0;i<(int32_t)width;++i) {
            uint32_t sum=fc_span_separate(span_half(g_esi),wide)+g_edx;
            uint32_t rb=wide?0xf81f:0x7c1f;
            uint32_t green=wide?0x07c0:0x03e0;
            g_eax=(sum>>1)&rb;
            g_ecx=g_eax|((sum>>(wide?17:16))&green);
            span_pixel(g_esi,g_ecx);
            g_esi+=2;
        }
        g_esi+=2*gap;
    } while ((int32_t)--height>0);
    if (wide) g_eax=gap;
}
static inline void box_fill(uint32_t width,uint32_t row_bytes) {
    uint32_t pair=g_edx|(g_edx<<16);
    if ((int32_t)width<=0) return;
    /* A pair may start at X odd and straddle two aligned dwords. Keep
       one four-byte write per pair, then consume the low width bit. */
    for (uint32_t n=row_bytes>>2;n;--n,g_esi+=4) span_store(g_esi,pair);
    if (width&1) {
        span_pixel(g_esi,g_edx);
        g_esi+=2;
    }
}
static inline void box_accumulate(unsigned subtract) {
    unsigned wide=span_byte(SPAN_WIDE)!=0;
    uint32_t colour=span_half(g_esi);
    FcSpanRgb a=fc_span_unpack(colour,wide),b=fc_span_unpack(g_edx,wide);
    FcSpanRgb combined=subtract?fc_span_delta(a,b):fc_span_sum(a,b);
    /* At the clamp continuation DI has only red and green packed.
       Wide mode computed red using two 16-bit shifts but a 32-bit
       add/subtract. The retained upper bits are live on that edge. */
    g_ebx=b.g;
    g_edi=fc_span_pack(fc_span_rgb(fc_span_saturate(combined.r),
                                  fc_span_saturate(combined.g),0),wide)
          |(wide && combined.r<=31 ?
              ((subtract?g_ecx-g_edi:g_eax+g_edi)&0xffff0000u)<<11:0);
    g_ecx=subtract?b.b:a.b;
    g_eax=combined.b;
}
static void draw_box(unsigned entry) {
    uint32_t sp=g_esp+(entry?40:0);
    uint32_t mode,xmax,ymax,wide,red,green,blue,fifth_shift,carry;
    switch (entry) {
    case 1: goto twice;
    case 2: goto seven_fourths;
    case 3: goto eight_fifths;
    case 4: goto three_halves;
    case 5: goto five_fourths;
    case 6: goto four_fifths;
    case 7: goto fifth_height;
    case 8: goto three_fourths;
    case 9: goto half;
    case 10: goto half_height;
    case 11: goto scaled_height;
    case 12: goto clip;
    case 13: goto attach_blue;
    case 14: goto set_stride;
    case 15: goto add_row;
    case 16: goto add_pixel;
    case 17: goto max_blue;
    case 18: goto emit_add;
    case 19: goto add_next;
    case 20: goto sub_row;
    case 21: goto sub_pixel;
    case 22: goto zero_blue;
    case 23: goto emit_sub;
    case 24: goto sub_next;
    default: break;
    }
    MEM32(sp-28)=g_ebx;
    MEM32(sp-32)=g_ebp;
    MEM32(sp-36)=g_esi;
    MEM32(sp-40)=g_edi;
    g_esp=sp-40;
    g_edi=MEM32(sp+4);
    mode=span_byte(g_edi+6);
    g_ebx=span_i16(g_edi+44);
    g_ebp=span_i16(g_edi+46);
    g_esi=span_i16(g_edi+40);
    MEM8(sp+4)=(uint8_t)mode;
    g_eax=span_word(BOX_SCALE);
    MEM32(sp-20)=g_ebx;
    MEM8(sp-21)=mode==2;
    player_sub(g_eax,9);
    g_ecx=span_i16(g_edi+42);
    MEM32(sp-16)=g_ebp;
    /* Scale 1 uses the same rounded intermediate as 5 and then halves it. */
    switch (g_eax) {
    case 0: goto half;
    case 1: case 5: goto five_fourths;
    case 2: goto three_fourths;
    case 3: goto four_fifths;
    case 6: goto three_halves;
    case 7: goto eight_fifths;
    case 8: goto seven_fourths;
    case 9: goto twice;
    default: goto clip; /* Native size (4) and unknown scales. */
    }
twice:
    SPAN_AT(0x41056a);
    g_ebx*=2;
    g_ecx*=2;
    g_esi*=2;
    MEM32(sp-20)=g_ebx;
    span_shl(g_ebp,1);
    g_ebp*=2;
    goto scaled_height;
seven_fourths:
    SPAN_AT(0x41057b);
    g_ecx=box_seven_fourths(g_ecx);
    g_esi=box_seven_fourths(g_esi);
    g_ebx=box_seven_fourths(g_ebx);
    g_eax=2*g_ebp;
    player_sub(g_eax,fc_asr32(g_ebp,2));
    g_edx=g_ebp=box_seven_fourths(g_ebp);
    MEM32(sp-20)=g_ebx;
    goto scaled_height;
eight_fifths:
    SPAN_AT(0x4105b5);
    fifth_shift=3;
    goto scale_fifths;
four_fifths:
    SPAN_AT(0x41065d);
    fifth_shift=2;
scale_fifths:
    g_ecx=box_fifths(g_ecx<<fifth_shift);
    g_esi=box_fifths(g_esi<<fifth_shift);
    g_eax=(g_ebx<<fifth_shift)>>31;
    g_ebx=g_edx=box_fifths(g_ebx<<fifth_shift);
    MEM32(sp-20)=g_ebx;
    span_shl(g_ebp,fifth_shift);
    g_ebp<<=fifth_shift;
fifth_height:
    SPAN_AT(0x4106a3);
    g_eax=g_ebp>>31;
    g_ebp=g_edx=box_fifths(g_ebp);
    player_add(g_edx-g_eax,g_eax);
    goto scaled_height;
three_halves:
    SPAN_AT(0x410600);
    g_ecx+=fc_asr32(g_ecx,1);
    g_esi+=fc_asr32(g_esi,1);
    g_edx=fc_asr32(g_ebx,1);
    g_eax=fc_asr32(g_ebp,1);
    g_ebx+=g_edx;
    MEM32(sp-20)=g_ebx;
    player_add(g_ebp,g_eax);
    g_ebp+=g_eax;
    goto scaled_height;
five_fourths:
    SPAN_AT(0x410621);
    g_ecx+=fc_asr32(g_ecx,2);
    g_esi+=fc_asr32(g_esi,2);
    g_ebx+=fc_asr32(g_ebx,2);
    g_edx=fc_asr32(g_ebp,2);
    g_ebp+=g_edx;
    player_sub(g_eax,1);
    MEM32(sp-20)=g_ebx;
    MEM32(sp-16)=g_ebp;
    if (g_eax!=1) goto clip;
    g_ecx=fc_asr32(g_ecx,1);
    g_esi=fc_asr32(g_esi,1);
    player_shift(fc_asr32(g_ebx,1),g_ebx&1);
    g_ebx=fc_asr32(g_ebx,1);
    MEM32(sp-20)=g_ebx;
    goto half_height;
three_fourths:
    SPAN_AT(0x4106b7);
    g_ecx-=fc_asr32(g_ecx,2);
    g_esi-=fc_asr32(g_esi,2);
    g_edx=fc_asr32(g_ebx,2);
    g_eax=fc_asr32(g_ebp,2);
    g_ebx-=g_edx;
    MEM32(sp-20)=g_ebx;
    player_sub(g_ebp,g_eax);
    g_ebp-=g_eax;
    goto scaled_height;
half:
    SPAN_AT(0x4106d9);
    g_ecx=fc_asr32(g_ecx,1);
    g_esi=fc_asr32(g_esi,1);
    if (g_ebx!=1) {
        g_ebx=fc_asr32(g_ebx,1);
        MEM32(sp-20)=g_ebx;
    }
    player_sub(g_ebp,1);
    if (g_ebp==1) goto clip;
half_height:
    SPAN_AT(0x4106ed);
    player_shift(fc_asr32(g_ebp,1),g_ebp&1);
    g_ebp=fc_asr32(g_ebp,1);
scaled_height:
    SPAN_AT(0x4106ef);
    MEM32(sp-16)=g_ebp;
clip:
    SPAN_AT(0x4106f3);
    if ((int32_t)g_ebx<1 || (int32_t)g_ebp<1 ||
        (int32_t)g_esi>=(int32_t)span_word(SPAN_LIMIT) ||
        (int32_t)g_ecx>=(int32_t)span_word(SPAN_LIMIT+4)) goto done;
    g_eax=g_ebx+g_esi;
    if ((int32_t)g_eax<=0) goto done;
    g_edx=g_ebp+g_ecx;
    if ((int32_t)g_edx<=0) goto done;
    if ((int32_t)g_esi<0) g_esi=0;
    if ((int32_t)g_ecx<0) g_ecx=0;
    xmax=span_word(SPAN_LIMIT);
    ymax=span_word(SPAN_LIMIT+4);
    if ((int32_t)g_eax>(int32_t)xmax) g_eax=xmax;
    if ((int32_t)g_edx>(int32_t)ymax) g_edx=ymax;
    MEM32(sp-20)=g_eax-g_esi;
    MEM32(sp-16)=g_edx-g_ecx;
    wide=span_byte(SPAN_WIDE)!=0;
    red=span_byte(g_edi+25);
    green=span_byte(g_edi+26);
    blue=span_byte(g_edi+27);
    MEM32(sp-12)=red;
    MEM32(sp-8)=green;
    MEM32(sp-4)=blue;
    g_ebx=127-blue;
    g_ebp=green;
    g_eax=fc_span_saturate(green>>2);
    g_edx=(fc_span_saturate(red>>2)<<5)|g_eax;
    span_shl(g_edx,wide?6:5);
    g_edx<<=wide?6:5;
attach_blue:
    SPAN_AT(0x410830);
    g_eax=(int32_t)g_ebx<0?g_ebx:0;
    g_ebx=MEM32(sp-4);
    g_eax=fc_asr32(g_eax+g_ebx,2);
    g_edx|=g_eax;
    if (!(span_byte(g_edi+4)&8)) {
        g_eax=fc_span_al(g_eax,0);
        MEM8(sp+4)=0;
        fc_frame_test8(0,0);
    } else if (MEM8(sp+4)==2) {
        MEM8(sp+4)=1;
        g_eax=fc_span_al(g_eax,0);
        fc_frame_test8(0,0);
    } else {
        wide=span_byte(SPAN_WIDE);
        g_ebx=fc_span_al(g_ebx,wide);
        g_eax=fc_span_al(g_eax,1);
        g_edi=wide?g_edx&0xf81f:(g_edx&0x3e0)<<15;
        g_edx=fc_span_separate(g_edx,wide);
        player_test(g_edx);
    }
set_stride:
    SPAN_AT(0x410893);
    g_edi=span_word(SPAN_PITCH);
    g_ebx=2*MEM32(sp-20);
    g_ecx*=g_edi;
    g_ebp=fc_asr32(g_edi-g_ebx,1);
    g_edi=span_word(SPAN_FRAME)+g_ecx;
    MEM32(sp-4)=g_ebp;
    g_esi=2*g_esi+g_edi;
    if ((uint8_t)g_eax!=0) {
        box_half_mix(MEM32(sp-20),MEM32(sp-16),g_ebp);
        goto done;
    }
    if (!MEM8(sp+4)) {
        g_eax=MEM32(sp-20);
        MEM32(sp+4)=2*g_ebp;
        do {
            box_fill(g_eax,g_ebx);
            g_esi+=MEM32(sp+4);
            g_ecx=MEM32(sp-16)-1;
            MEM32(sp-16)=g_ecx;
        } while ((int32_t)g_ecx>0);
        goto done;
    }
    g_eax=fc_span_al(g_eax,MEM8(sp-21));
    g_ebp=MEM32(sp-20);
    fc_frame_test8(g_eax,g_eax);
    if (!(uint8_t)g_eax) goto sub_row;
add_row:
    SPAN_AT(0x410994);
    player_test(g_ebp);
    if ((int32_t)g_ebp<=0) goto add_next;
add_pixel:
    SPAN_AT(0x41099c);
    box_accumulate(0);
    fc_frame_cmp16(g_eax,31);
    if ((uint16_t)g_eax<=31) goto emit_add;
max_blue:
    SPAN_AT(0x410a50);
    g_eax=31;
emit_add:
    SPAN_AT(0x410a55);
    g_edi|=g_eax;
    span_pixel(g_esi,g_edi);
    g_esi+=2;
    carry=g_esi<2;
    span_dec(g_ebp,carry);
    if (--g_ebp) goto add_pixel;
    g_ebp=MEM32(sp-20);
add_next:
    SPAN_AT(0x410a68);
    g_eax=MEM32(sp-16)-1;
    g_ecx=MEM32(sp-4);
    g_esi+=2*g_ecx;
    MEM32(sp-16)=g_eax;
    player_test(g_eax);
    if ((int32_t)g_eax>0) goto add_row;
    goto done;

/* The original saved predicate rules out subtraction from an ordinary
   command. These labels remain directly callable with a captured frame. */
sub_row:
    SPAN_AT(0x410a88);
    player_test(g_ebp);
    if ((int32_t)g_ebp<=0) goto sub_next;
sub_pixel:
    SPAN_AT(0x410a90);
    box_accumulate(1);
    span_test16(g_eax);
    if ((int16_t)g_eax>=0) goto emit_sub;
zero_blue:
    SPAN_AT(0x410b33);
    g_eax=0;
    player_test(0);
emit_sub:
    SPAN_AT(0x410b35);
    g_edi|=g_eax;
    span_pixel(g_esi,g_edi);
    g_esi+=2;
    span_dec(g_ebp,g_esi<2);
    if (--g_ebp) goto sub_pixel;
    g_ebp=MEM32(sp-20);
sub_next:
    SPAN_AT(0x410b48);
    g_esi+=2*MEM32(sp-4);
    g_eax=MEM32(sp-16)-1;
    MEM32(sp-16)=g_eax;
    player_test(g_eax);
    if ((int32_t)g_eax>0) goto sub_row;
done:
    g_edi=MEM32(sp-40);
    g_esi=MEM32(sp-36);
    g_ebp=MEM32(sp-32);
    g_ebx=MEM32(sp-28);
    player_add(sp-24,24);
    g_esp=sp+4;
}

void fc_guest_drawbox(void) { draw_box(0); }
void fc_guest_resume_drawbox_0(void) { draw_box(1); }
void fc_guest_resume_drawbox_1(void) { draw_box(2); }
void fc_guest_resume_drawbox_2(void) { draw_box(3); }
void fc_guest_resume_drawbox_3(void) { draw_box(4); }
void fc_guest_resume_drawbox_4(void) { draw_box(5); }
void fc_guest_resume_drawbox_5(void) { draw_box(6); }
void fc_guest_resume_drawbox_6(void) { draw_box(7); }
void fc_guest_resume_drawbox_7(void) { draw_box(8); }
void fc_guest_resume_drawbox_8(void) { draw_box(9); }
void fc_guest_resume_drawbox_9(void) { draw_box(10); }
void fc_guest_resume_drawbox_10(void) { draw_box(11); }
void fc_guest_resume_drawbox_11(void) { draw_box(12); }
void fc_guest_resume_drawbox_12(void) { draw_box(13); }
void fc_guest_resume_drawbox_13(void) { draw_box(14); }
void fc_guest_resume_drawbox_14(void) { draw_box(15); }
void fc_guest_resume_drawbox_15(void) { draw_box(16); }
void fc_guest_resume_drawbox_16(void) { draw_box(17); }
void fc_guest_resume_drawbox_17(void) { draw_box(18); }
void fc_guest_resume_drawbox_18(void) { draw_box(19); }
void fc_guest_resume_drawbox_19(void) { draw_box(20); }
void fc_guest_resume_drawbox_20(void) { draw_box(21); }
void fc_guest_resume_drawbox_21(void) { draw_box(22); }
void fc_guest_resume_drawbox_22(void) { draw_box(23); }
void fc_guest_resume_drawbox_23(void) { draw_box(24); }
