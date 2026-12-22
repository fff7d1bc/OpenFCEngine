/* View commands and textured sprites share scale IDs, with separate
   origin and extent arithmetic. Signed divisions truncate toward zero. */
#include "rewrite_drawpacket_frame.h"

static void packet_rect(unsigned entry) {
    uint32_t sp=g_esp+(entry?20:0),fraction_x,fraction_y;
    unsigned bits;
    switch (entry) {
    case 1: goto twice;
    case 2: goto seven_fourths;
    case 3: goto eight_fifths;
    case 4: goto three_halves;
    case 5: goto five_fourths;
    case 6: goto single;
    case 7: goto four_fifths;
    case 8: goto fifth_height;
    case 9: goto three_fourths;
    case 10: goto half;
    case 11: goto expand;
    default: break;
    }
    MEM32(sp-4)=g_ecx;
    g_ecx=MEM32(sp+4);
    dp_save(sp-4);
    g_eax=fc_dp_al(g_eax,dp_byte(g_ecx+10));
    g_ebx=dp_i16(g_ecx+DP_XY);
    g_edi=dp_i16(g_ecx+DP_XY+2);
    g_ebp=MEM8(sp+4)=(uint8_t)g_eax;
    g_eax=fc_dp_al(g_eax,dp_byte(g_ecx+11));
    g_esi=MEM8(sp-4)=(uint8_t)g_eax;
    /* Both extents are unsigned. The signed negative exits are unreachable. */
    g_eax=fc_dp_al(g_eax,dp_byte(g_ecx+4)&7);
    dp_cmp8(g_eax,5);
    if ((uint8_t)g_eax!=5) goto expand;
    g_eax=dp_word(DP_SCALE);
    player_sub(g_eax,9);
    /* Scale 1 shares the five-fourths calculation before halving. */
    switch (g_eax) {
    case 0: goto half;
    case 1: case 5: goto five_fourths;
    case 2: goto three_fourths;
    case 3: goto four_fifths;
    case 4: goto single;
    case 6: goto three_halves;
    case 7: goto eight_fifths;
    case 8: goto seven_fourths;
    case 9: goto twice;
    default: goto expand;
    }
twice:
    DP_AT(0x410331);
    g_edi*=2;
    g_ebx*=2;
    g_ebp*=4;
    dp_shl(g_esi,2);
    g_esi*=4;
    goto expand;
seven_fourths:
    DP_AT(0x410340);
    g_edi=2*g_edi-fc_dp_asr(g_edi,2);
    g_ebx=2*g_ebx-fc_dp_asr(g_ebx,2);
    g_ebp=3*g_ebp+fc_dp_asr(g_ebp,1);
    g_eax=3*g_esi;
    g_edx=fc_dp_asr(g_esi,1);
    player_add(g_edx,g_eax);
    g_esi=g_edx+=g_eax;
    goto expand;
eight_fifths:
    DP_AT(0x410374);
    bits=3;
    goto scale_fifths;
four_fifths:
    DP_AT(0x410408);
    bits=2;
scale_fifths:
    g_edi=fc_dp_fifth(g_edi<<bits);
    g_ebx=fc_dp_fifth(g_ebx<<bits);
    g_eax=(g_ebp<<(bits+1))>>31;
    g_edx=g_ebp=fc_dp_fifth(g_ebp<<(bits+1));
    dp_shl(g_esi,bits+1);
    g_esi<<=bits+1;
fifth_height:
    DP_AT(0x41044a);
    g_eax=g_esi>>31;
    g_edx=g_esi=fc_dp_fifth(g_esi);
    player_add(g_edx-g_eax,g_eax);
    goto expand;
three_halves:
    DP_AT(0x4103bb);
    g_edx=fc_dp_asr(g_edi,1);
    g_eax=fc_dp_asr(g_ebx,1);
    g_edi+=g_edx;
    player_add(g_ebx,g_eax);
    g_ebx+=g_eax;
    g_ebp*=3;
    g_esi*=3;
    goto expand;
five_fourths:
    DP_AT(0x4103d3);
    g_edi+=fc_dp_asr(g_edi,2);
    g_ebx+=fc_dp_asr(g_ebx,2);
    g_ebp=2*g_ebp+fc_dp_asr(g_ebp,1);
    g_edx=fc_dp_asr(g_esi,1);
    g_esi=2*g_esi+g_edx;
    player_sub(g_eax,1);
    if (g_eax==1) {
        g_edi=fc_dp_asr(g_edi,1);
        g_ebx=fc_dp_asr(g_ebx,1);
        g_ebp=fc_dp_asr(g_ebp,1);
        dp_sar(g_esi,1);
        g_esi=fc_dp_asr(g_esi,1);
    }
    goto expand;
single:
    DP_AT(0x410402);
    g_ebp*=2;
    dp_shl(g_esi,1);
    g_esi*=2;
    goto expand;
three_fourths:
    DP_AT(0x41045e);
    g_edi-=fc_dp_asr(g_edi,2);
    g_ebx-=fc_dp_asr(g_ebx,2);
    g_edx=fc_dp_asr(g_ebp,1);
    g_eax=fc_dp_asr(g_esi,1);
    g_ebp+=g_edx;
    player_add(g_esi,g_eax);
    g_esi+=g_eax;
    goto expand;
half:
    DP_AT(0x41047a);
    g_edi=fc_dp_asr(g_edi,1);
    dp_sar(g_ebx,1);
    g_ebx=fc_dp_asr(g_ebx,1);
expand:
    DP_AT(0x41047e);
    /* The fourth vertex uses the first U and the last V. Compute UV
       edges from the original byte sizes, never from their scaled values. */
    fraction_x=dp_byte(g_ecx+8);
    dp_store16(g_ecx+52,g_ebx);
    dp_store16(g_ecx+40,g_ebx);
    g_ebx+=g_ebp;
    dp_store16(g_ecx+48,g_ebx);
    dp_store16(g_ecx+44,g_ebx);
    dp_store16(g_ecx+54,g_edi+g_esi);
    dp_store16(g_ecx+50,g_edi+g_esi);
    dp_store8(g_ecx+14,fraction_x);
    fraction_y=dp_byte(g_ecx+9);
    g_edx=fc_dp_al(g_edx,fraction_y);
    fraction_x+=MEM8(sp+4);
    g_ebx=fc_dp_al(g_ebx,MEM8(sp-4));
    dp_store8(g_ecx+12,fraction_x);
    dp_store8(g_ecx+10,fraction_x);
    dp_store16(g_ecx+46,g_edi);
    dp_store16(g_ecx+42,g_edi);
    dp_store8(g_ecx+15,fraction_y+g_ebx);
    dp_store8(g_ecx+13,fraction_y+g_ebx);
    dp_store8(g_ecx+11,fraction_y);
    g_eax=dp_word(DP_HEIGHT);
    g_esi+=g_edi;
    player_sub(g_esi,g_eax);
    if ((int32_t)g_esi>(int32_t)g_eax) g_esi=g_eax;
    DP_INVOKE(sp-20,0x4104df,FC_ENTRY(fc_guest_packetpoly),g_ecx,0,g_edi,g_esi,4);
    dp_load(sp-4);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_packetrect(void) { packet_rect(0); }
void fc_guest_resume_packetrect_0(void) { packet_rect(1); }
void fc_guest_resume_packetrect_1(void) { packet_rect(2); }
void fc_guest_resume_packetrect_2(void) { packet_rect(3); }
void fc_guest_resume_packetrect_3(void) { packet_rect(4); }
void fc_guest_resume_packetrect_4(void) { packet_rect(5); }
void fc_guest_resume_packetrect_5(void) { packet_rect(6); }
void fc_guest_resume_packetrect_6(void) { packet_rect(7); }
void fc_guest_resume_packetrect_7(void) { packet_rect(8); }
void fc_guest_resume_packetrect_8(void) { packet_rect(9); }
void fc_guest_resume_packetrect_9(void) { packet_rect(10); }
void fc_guest_resume_packetrect_10(void) { packet_rect(11); }

static void packet_clip(unsigned entry) {
    uint32_t sp=g_esp+(entry?12:0);
    unsigned bits;
    switch (entry) {
    case 1: goto half;
    case 2: goto five_eighths;
    case 3: goto three_fourths;
    case 4: goto four_fifths;
    case 5: goto five_fourths;
    case 6: goto three_halves;
    case 7: goto eight_fifths;
    case 8: goto fifth_y;
    case 9: goto seven_fourths;
    case 10: goto twice;
    case 11: goto save_y;
    case 12: goto apply;
    default: break;
    }
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esp=sp-12;
    g_eax=dp_word(DP_SCALE);
    g_edi=MEM32(sp+4);
    player_sub(g_eax,9);
    g_esi=dp_i16(g_edi+DP_XY);
    g_ecx=dp_i16(g_edi+DP_XY+2);
    MEM32(sp+4)=g_esi;
    MEM32(sp-4)=g_ecx;
    switch (g_eax) {
    case 0: goto half;
    case 1: goto five_eighths;
    case 2: goto three_fourths;
    case 3: goto four_fifths;
    case 5: goto five_fourths;
    case 6: goto three_halves;
    case 7: goto eight_fifths;
    case 8: goto seven_fourths;
    case 9: goto twice;
    default: goto apply; /* Native size (4) and unknown scales. */
    }
half:
    DP_AT(0x41131c);
    g_esi=fc_dp_asr(g_esi,1);
    MEM32(sp+4)=g_esi;
    dp_sar(g_ecx,1);
    g_ecx=fc_dp_asr(g_ecx,1);
    goto save_y;
five_eighths:
    DP_AT(0x411329);
    g_eax=g_esi=fc_dp_asr(g_esi+fc_dp_asr(g_esi,2),1);
    g_edx=g_ecx+fc_dp_asr(g_ecx,2);
    dp_sar(g_edx,1);
    g_ecx=g_edx=fc_dp_asr(g_edx,1);
    MEM32(sp+4)=g_esi;
    goto save_y;
three_fourths:
    DP_AT(0x411348);
    g_eax=fc_dp_asr(g_esi,2);
    g_edx=fc_dp_asr(g_ecx,2);
    g_esi-=g_eax;
    MEM32(sp+4)=g_esi;
    player_sub(g_ecx,g_edx);
    g_ecx-=g_edx;
    goto save_y;
four_fifths:
    DP_AT(0x41135f);
    bits=2;
    goto scale_fifths;
five_fourths:
    DP_AT(0x411381);
    bits=2;
    goto scale_fraction;
three_halves:
    DP_AT(0x411395);
    bits=1;
scale_fraction:
    g_eax=fc_dp_asr(g_esi,bits);
    g_edx=fc_dp_asr(g_ecx,bits);
    g_esi+=g_eax;
    MEM32(sp+4)=g_esi;
    player_add(g_ecx,g_edx);
    g_ecx+=g_edx;
    goto save_y;
eight_fifths:
    DP_AT(0x4113a7);
    bits=3;
scale_fifths:
    g_eax=(g_esi<<bits)>>31;
    g_esi=g_edx=fc_dp_fifth(g_esi<<bits);
    MEM32(sp+4)=g_esi;
    dp_shl(g_ecx,bits);
    g_ecx<<=bits;
fifth_y:
    DP_AT(0x4113c7);
    /* EAX carries the low product of the original /5 lowering. */
    g_eax=0x66666667u*g_ecx;
    g_edx=g_ecx>>31;
    g_ecx=fc_dp_fifth(g_ecx);
    player_add(g_ecx-g_edx,g_edx);
    goto save_y;
seven_fourths:
    DP_AT(0x4113db);
    g_edx=2*g_esi;
    g_esi=g_edx-fc_dp_asr(g_esi,2);
    g_eax=fc_dp_asr(g_ecx,2);
    MEM32(sp+4)=g_esi;
    player_sub(2*g_ecx,g_eax);
    g_ecx=2*g_ecx-g_eax;
    goto save_y;
twice:
    DP_AT(0x4113f6);
    g_esi*=2;
    MEM32(sp+4)=g_esi;
    dp_shl(g_ecx,1);
    g_ecx*=2;
save_y:
    DP_AT(0x4113fe);
    MEM32(sp-4)=g_ecx;
apply:
    DP_AT(0x411402);
    g_eax=dp_byte(g_edi+4)&31;
    player_sub(g_eax,8);
    if (g_eax==8) {
        dp_store(DP_WIDTH,g_esi);
        dp_store(DP_HEIGHT,g_ecx);
        dp_store(0x48c988,g_esi);
        dp_store(0x48c98c,g_ecx);
        dp_store(0x48c998,fc_dp_fbits((float)(int32_t)MEM32(sp+4)));
        dp_store(0x48c99c,fc_dp_fbits((float)(int32_t)MEM32(sp-4)));
    } else {
        player_sub(g_eax,16);
        if (g_eax==16) {
            g_ecx*=dp_word(DP_PITCH);
            g_edx=dp_word(DP_PIXELS);
            player_add(g_edx,g_ecx);
            g_edx+=g_ecx;
            g_eax=g_edx+2*g_esi;
            dp_store(DP_FRAME,g_eax);
        }
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_packetclip(void) { packet_clip(0); }
void fc_guest_resume_packetclip_0(void) { packet_clip(1); }
void fc_guest_resume_packetclip_1(void) { packet_clip(2); }
void fc_guest_resume_packetclip_2(void) { packet_clip(3); }
void fc_guest_resume_packetclip_3(void) { packet_clip(4); }
void fc_guest_resume_packetclip_4(void) { packet_clip(5); }
void fc_guest_resume_packetclip_5(void) { packet_clip(6); }
void fc_guest_resume_packetclip_6(void) { packet_clip(7); }
void fc_guest_resume_packetclip_7(void) { packet_clip(8); }
void fc_guest_resume_packetclip_8(void) { packet_clip(9); }
void fc_guest_resume_packetclip_9(void) { packet_clip(10); }
void fc_guest_resume_packetclip_10(void) { packet_clip(11); }
void fc_guest_resume_packetclip_11(void) { packet_clip(12); }
