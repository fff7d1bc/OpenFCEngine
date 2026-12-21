/* Draw the original tiny square footprint with optional saturated
   subtraction. Several scale selectors intentionally share an inherited
   width slot. Do not initialize that slot in their continuation. */
#include "rewrite_drawpacket_frame.h"
static inline uint32_t dot_delta(uint32_t value,uint32_t amount) {
    return value<amount?0:value-amount;
}
static void dot_subtract(void) {
    uint32_t wide=dp_byte(DP_WIDE);
    g_eax=fc_dp_ax(g_eax,dp_half(g_edi));
    unsigned green=wide?6:5;
    uint32_t red;
    if (wide) {
        /* Red is shifted as a word. The original copies only SI/CX
           before the full-width subtraction, retaining the upper halves. */
        red=fc_dp_ax(g_ecx,(g_eax&65535)>>11)-fc_dp_ax(g_esi,(g_edx&65535)>>11);
        if ((int16_t)red<0) red=0;
    } else red=dot_delta((g_eax>>10)&31,(g_edx>>10)&31);
    g_ebx=(g_edx>>green)&31;
    uint32_t mid=dot_delta((g_eax>>green)&31,g_ebx);
    g_ecx=g_edx&(wide?63:31);
    g_eax=dot_delta(g_eax&31,g_ecx);
    g_esi=(red<<(green+5))|(mid<<green)|g_eax;
    player_test(g_esi);
    dp_store16(g_edi,g_esi);
}
static void packet_point(unsigned entry) {
    uint32_t sp=g_esp+(entry?28:0);
    uint32_t wide,red,blue,packet;
    switch (entry) {
    case 1: goto one;
    case 2: goto two;
    case 3: goto three;
    case 4: goto four;
    case 5: goto size;
    case 6: goto row;
    case 7: goto begin;
    case 8: goto pixel;
    case 9: goto advance;
    default: break;
    }
    wide=dp_byte(DP_WIDE);
    dp_save(sp-12);
    packet=MEM32(sp+4);
    if (wide) {
        red=dp_byte(packet+25);
        blue=dp_byte(packet+27);
        g_ebp=dp_byte(packet+26);
    } else {
        g_ebp=dp_byte(packet+26);
        red=dp_byte(packet+25);
        blue=dp_byte(packet+27);
    }
    g_edx=((fc_dp_shade(red)*32+fc_dp_shade(g_ebp))<<(wide?6:5))|fc_dp_shade(blue);
    g_edi=dp_i16(packet+42);
    g_edi*=dp_word(DP_PITCH);
    g_ebx=1;
    g_esi=dp_i16(packet+40);
    g_ecx=dp_word(DP_FRAME)+g_edi;
    MEM32(sp+4)=(dp_byte(packet+4)&8) && dp_byte(packet+6)==2;
    g_eax=dp_word(DP_SCALE);
    player_sub(g_eax,9);
    /* Fractional modes 1, 3 and 7 inherit the width, just like unknown
       scales. The slot is intentionally left untouched for those modes. */
    switch (g_eax) {
    case 0: goto one;
    case 2: case 4: goto two;
    case 5: case 6: goto three;
    case 8: case 9: goto four;
    default: goto size;
    }
one:
    DP_AT(0x411192);
    MEM32(sp-12)=g_ebx;
    goto size;
two:
    DP_AT(0x411198);
    MEM32(sp-12)=2;
    goto size;
three:
    DP_AT(0x4111a2);
    MEM32(sp-12)=3;
    goto size;
four:
    DP_AT(0x4111ac);
    MEM32(sp-12)=4;
size:
    DP_AT(0x4111b4);
    g_ebp=MEM32(sp-12);
    g_ecx+=g_esi*2;
    MEM32(sp-8)=g_ecx;
    if ((int32_t)g_ebp<=0) goto done;
    player_test(g_ebp);
    MEM32(sp-4)=g_ebp;
    goto begin;
row:
    DP_AT(0x4111cd);
    g_ebp=MEM32(sp-12);
begin:
    DP_AT(0x4111d1);
    g_edi=g_ecx;
pixel:
    DP_AT(0x4111d3);
    g_eax=fc_dp_al(g_eax,MEM8(sp+4));
    if ((uint8_t)g_eax) dot_subtract();
    else {
        dp_test8(g_eax,g_eax);
        dp_store16(g_edi,g_edx);
    }
advance:
    DP_AT(0x411295);
    g_edi+=2;
    dp_dec(g_ebp,g_edi<2);
    if (--g_ebp) goto pixel;
    g_ecx=MEM32(sp-8);
    g_esi=dp_word(DP_PITCH);
    g_eax=MEM32(sp-4);
    g_ecx+=g_esi;
    dp_dec(g_eax,g_ecx<g_esi);
    MEM32(sp-8)=g_ecx;
    MEM32(sp-4)=--g_eax;
    if (g_eax) goto row;
done:
    dp_load(sp-12);
    player_add(sp-12,12);
    g_esp=sp+4;
}
void fc_guest_packetpoint(void) { packet_point(0); }
void fc_guest_resume_packetpoint_0(void) { packet_point(1); }
void fc_guest_resume_packetpoint_1(void) { packet_point(2); }
void fc_guest_resume_packetpoint_2(void) { packet_point(3); }
void fc_guest_resume_packetpoint_3(void) { packet_point(4); }
void fc_guest_resume_packetpoint_4(void) { packet_point(5); }
void fc_guest_resume_packetpoint_5(void) { packet_point(6); }
void fc_guest_resume_packetpoint_6(void) { packet_point(7); }
void fc_guest_resume_packetpoint_7(void) { packet_point(8); }
void fc_guest_resume_packetpoint_8(void) { packet_point(9); }
