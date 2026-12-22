/* A packet is 56 bytes. Submission first reads signed depth keys, then
   replaces those keys with a stable chain through eight-byte bucket nodes.
   Two spare packets can precede this chain for split views. */
#include "rewrite_drawpacket_frame.h"
#include "platform/rewrite_display.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/wide.h"
#endif

void fc_guest_bucketreset(void) {
    g_ecx=dp_word(DP_COUNT);
    g_eax=dp_word(DP_BUCKETS)+8*g_ecx;
    player_test(g_ecx);
    if ((int32_t)g_ecx>=0) {
        g_edx=g_ecx+1;
        do {
            g_ecx=g_eax-8;
            dp_store(g_eax,g_ecx);
            g_eax=g_ecx;
        } while (--g_edx);
        dp_dec(1,0);
    }
    dp_store(g_eax+8,0);
    g_esp+=4;
}

void fc_guest_submitview(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    dp_store(DP_VIEW,g_eax);
    DP_INVOKE(sp,0x4114cb,FC_ENTRY(fc_guest_submitpackets),0);
    g_eax=dp_word(DP_ROTATION)+1;
    g_ecx=dp_word(DP_PLAYERS);
    player_sub(g_eax,g_ecx);
    dp_store(DP_ROTATION,g_eax);
    if ((int32_t)g_eax>=(int32_t)g_ecx) dp_store(DP_ROTATION,0);
    g_esp=sp+4;
}

/* This import is the existing renderer's four-word service. Resolve the
   actual guest slot on every invocation, retaining its stdcall cleanup. */
static void packet_setup_import(uint32_t top) {
    MEM32(top-4)=g_eax;
    MEM32(top-8)=64;
    MEM32(top-12)=g_ecx;
    MEM32(top-16)=0x45b1c0;
    g_esp=top-16;
    uint32_t target=dp_word(0x5144b0);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t handler=RECOMP_RESOLVE_SITE(target);
    if (handler) dp_child(0x41163d,handler,top-16,0);
    else {
        if (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
}
static void packet_setup_colours(uint32_t top) {
    uint32_t format=dp_byte(DP_WIDE);
    g_ebx=fc_dp_al(g_ebx,format);
    unsigned shift=format!=0;
    for (g_esi=0;g_esi<128;++g_esi) {
        for (g_edx=0;g_edx<32;++g_edx) {
            uint32_t lane=2*(128*g_edx+g_esi);
            uint32_t shade=fc_dp_intensity(g_esi,g_edx);
            dp_store16(0x499b70+lane,shade<<(10+shift));
            g_ebp=shade<<(5+shift);
            dp_store16(0x49bb70+lane,g_ebp);
            dp_store16(0x49db70+lane,shade);
        }
    }
    g_edi=32*127;
    g_eax=top+16;
    g_ecx=0x460cdd-0x45b1c0;
    player_sub(0x460cdd,0x45b1c0);
    packet_setup_import(top);
    dp_child(0x411643,FC_ENTRY(fc_guest_rasterinit),g_esp,0);
    for (g_edi=0;g_edi<128;++g_edi)
        for (g_ecx=0;g_ecx<32;++g_ecx) {
            g_eax=fc_dp_intensity(g_edi,g_ecx);
            dp_store8(0x48da20+32*g_edi+g_ecx,g_eax);
        }
    g_edx=127*32;
    player_sub(0x48ea20,0x48ea20);
}
void fc_guest_packetsetup(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    dp_save(sp-4);
    DP_INVOKE(sp-20,0x41150a,FC_ENTRY(fc_guest_heaprequest),16000);
    dp_store(DP_RECIP,g_eax);
    dp_store(g_eax,0);
    for (g_ecx=1;g_ecx<4000;++g_ecx) {
        g_edx=dp_word(DP_RECIP);
        dp_store(g_edx+4*g_ecx,0x40000000u/g_ecx);
    }
    MEM32(sp-4)=g_ecx;
    g_eax=MEM32(sp+4);
    g_ecx=DP_SIZE*g_eax;
    dp_shl(7*g_eax,3);
    DP_INVOKE(sp-20,0x411557,FC_ENTRY(fc_guest_heaprequest),g_ecx);
    g_esi=MEM32(sp+8);
    dp_store(DP_RECORDS,g_eax);
    dp_store(DP_CURSOR,g_eax);
    g_edx=8*(g_esi+1);
    dp_store(DP_ROTATION,0);
    DP_INVOKE(sp-20,0x41157f,FC_ENTRY(fc_guest_heaprequest),g_edx);
    dp_store(DP_BUCKETS,g_eax);
    player_test(g_esi);
    dp_store(DP_COUNT,g_esi);
    MEM32(sp-4)=g_esi;
    if ((int32_t)g_esi>=0) {
        g_eax+=4;
        g_ecx=g_esi;
        do {
            dp_store8(g_eax,0);
            g_eax+=8;
        } while (g_ecx--);
        dp_dec(0,g_eax<8);
        MEM32(sp-4)=g_ecx;
    }
    dp_child(0x4115ae,FC_ENTRY(fc_guest_bucketreset),sp-20,0);
    packet_setup_colours(sp-20);
    dp_load(g_esp+16);
    g_ecx=MEM32(g_esp+16);
    g_esp+=24;
}

/* A zero key always maps to the terminal bucket and does not participate
   in either extremum. The exact -0x400000 maximum uses the first head. */
static inline void packet_range(uint32_t frame) {
    g_ebx=0xc0000000;
    g_ebp=0x40000000;
    do {
        uint32_t key=dp_word(g_ecx);
        g_ecx-=DP_SIZE;
        if (key) {
            if ((int32_t)key>(int32_t)g_ebx) g_ebx=key;
            if ((int32_t)key<(int32_t)g_ebp) g_ebp=key;
        }
    } while (g_ecx>=g_edx);
    g_ecx=dp_word(DP_COUNT);
    g_esi=g_ebx-g_ebp;
    player_sub(g_ebx,g_ebp);
    int32_t numerator=(int32_t)(g_ecx+g_esi-1);
    g_eax=(uint32_t)(numerator/(int32_t)g_ecx);
    g_edx=(uint32_t)(numerator%(int32_t)g_ecx);
    DP_INVOKE(frame,0x40ca61,FC_ENTRY(fc_guest_exponent),g_eax);
    ++g_eax;
    g_ebx=g_ebx==0xffc00000?0:fc_dp_asr(g_esi,g_eax);
}
static inline void packet_order(void) {
    g_ecx=dp_word(DP_RECORDS);
    g_esi=dp_word(DP_BUCKETS);
    while (g_edi>=g_ecx) {
        uint32_t key=dp_word(g_edi);
        g_edx=fc_dp_bucket(key,g_ebp,g_eax);
        uint32_t bucket=g_esi+8*g_edx;
        uint32_t old=dp_word(bucket);
        dp_store(g_edi,old);
        dp_store(bucket,g_edi);
        g_ecx=dp_word(DP_RECORDS);
        g_edi-=DP_SIZE;
    }
}
static inline void packet_view_prefix(uint32_t head) {
    uint32_t origin=dp_word(DP_CURSOR);
    dp_store(DP_CURSOR,origin+DP_SIZE);
    dp_store8(origin+4,16);
    dp_store16(origin+DP_XY,!g_edi && dp_word(DP_ROTATION)?320:0);
    dp_store16(origin+DP_XY+2,0);
    dp_store(origin,dp_word(head));
    dp_store(head,origin);
    uint32_t extent=dp_word(DP_CURSOR);
    dp_store(DP_CURSOR,extent+DP_SIZE);
    dp_store8(extent+4,8);
    dp_store16(extent+DP_XY+2,480);
    player_add(g_edi?320:0,320);
    g_ecx=g_edi?640:320;
    dp_store16(extent+DP_XY,g_ecx);
    g_edx=dp_word(head);
    dp_store(extent,g_edx);
    dp_store(head,extent);
}
static inline int packet_view_eligible(void) {
    uint32_t slot=0x487080+20*dp_word(DP_SCALE);
    dp_store(DP_FRAME,dp_word(DP_PIXELS));
    g_ecx=dp_word(slot);
    uint32_t height=dp_word(slot+4);
    dp_store(DP_WIDTH,g_ecx);
    dp_store(DP_HEIGHT,height);
    uint32_t w=dp_word(DP_WIDTH);
    dp_store(0x48c98c,height);
    g_eax=dp_word(DP_ROLE);
    player_test(g_eax);
    dp_store(0x48c998,fc_dp_fbits((float)(int32_t)w));
    uint32_t h=dp_word(DP_HEIGHT);
    dp_store(0x48c988,g_ecx);
    dp_store(0x48c99c,fc_dp_fbits((float)(int32_t)h));
    if ((int32_t)g_eax<0) return 1;
    g_ecx=fc_dp_al(g_ecx,dp_byte(DP_SPLIT));
    if ((uint8_t)g_ecx) return 1;
    g_ecx=dp_word(DP_VIEW);
    g_eax&=15;
    player_sub(g_ecx,g_eax);
    return g_ecx==g_eax;
}
static void packet_present(uint32_t frame,uint32_t head) {
    if (packet_view_eligible()) {
        fc_select_software_display();
        g_eax=dp_word(0x511f90);
        player_test(g_eax);
        {
            g_ecx=head;
            DP_INVOKE(frame,0x40cc15,FC_ENTRY(fc_guest_drawpackets),head);
        }
    }
    dp_child(0x40cc1d,FC_ENTRY(fc_guest_unlockback),frame,0);
    dp_child(0x40cc22,FC_ENTRY(fc_guest_bucketreset),frame,0);
}
void fc_guest_submitpackets(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_wide_capture();
#endif
    uint32_t sp=g_esp;
    g_eax=dp_word(DP_CURSOR);
    g_edx=dp_word(DP_RECORDS);
    MEM32(sp-4)=g_edi;
    g_ecx=g_edi=g_eax-DP_SIZE;
    player_sub(g_ecx,g_edx);
    if (g_ecx>=g_edx) {
        MEM32(sp-8)=g_esi;
        MEM32(sp-12)=g_ebp;
        MEM32(sp-16)=g_ebx;
        packet_range(sp-16);
        packet_order();
        uint32_t head=g_esi+8*(g_ebx+1);
        uint32_t split=dp_byte(DP_SPLIT);
        g_edi=MEM32(sp+4);
        if (split || g_edi) packet_view_prefix(head);
        else player_test(g_edi);
        g_eax=dp_word(DP_RECORDS);
        dp_store(DP_CURSOR,g_eax);
        dp_child(0x40cb45,FC_ENTRY(fc_guest_lockback),sp-16,0);
        packet_present(sp-16,head);
        g_ebx=MEM32(sp-16);
        g_ebp=MEM32(sp-12);
        g_esi=MEM32(sp-8);
    }
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}
