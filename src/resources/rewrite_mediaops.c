/* Windows media services. Callers own the archive, surfaces and
   speech state. The DirectDraw shim still selects the presentation path. */
#include "rewrite_mediaops_frame.h"
#include "rewrite_stream_layout.h"

enum {
    MO_ORIGIN_X=0x49fea0, MO_ORIGIN_Y=0x49fea4, MO_FRONT=0x4a002c, MO_BACK=0x4a0030,
    MO_ACTIVE=0x4a0038, MO_SUSPENDED=0x4a0044, MO_WINDOW=0x4a0054,
    MO_OBJECTS=0x4a0510, MO_OBJECT_COUNT=0x4a0560,
    MO_LAST_INTERVAL=0x4a28c4, MO_INTERVALS=0x4a28cc, MO_CURSOR=0x4a28d4, MO_ARENA=0x4c9888,
    MO_MEDIUM=0x50e8dc, MO_LARGE=0x50e8e0, MO_CAPACITY=0x50e8e4, MO_SMALL=0x50e8e8,
    MO_DELETE=0x514490, MO_MESSAGE=0x51464c, MO_RECT=0x5146e0
};

/* The arena ends with a possible partial dword. Set up the half-open
   free interval before allocation. Each call to the guest constructor
   sees the most recent table and may itself move the allocation cursor. */
void fc_guest_resetmissionarena(void) {
    uint32_t sp=g_esp;
    g_edx=mo_word(MO_CAPACITY);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    g_edi=mo_word(MO_ARENA);
    g_esi=g_edx;
    g_eax=0;
    fc_frame_push(2);
    g_ecx=g_esi/4;
    mo_zero(0x4364d9,4);
    g_ecx=g_esi%4;
    mo_zero(0x4364e0,1);

    g_ecx=mo_word(MO_INTERVALS);
    g_eax=mo_word(MO_ARENA);
    mo_put(g_ecx,g_eax);
    g_ecx=mo_word(MO_INTERVALS);
    g_eax=mo_word(MO_ARENA);
    mo_put(g_ecx+4,g_eax);
    g_eax=mo_word(MO_ARENA);
    g_ecx=mo_word(MO_INTERVALS);
    player_add(g_edx,g_eax);
    g_edx+=g_eax;
    mo_put(g_ecx+8,g_edx);
    g_eax=mo_word(MO_INTERVALS);
    g_ecx=MEM32(sp+8);
    g_edx=mo_word(g_eax+8);
    mo_put(g_eax+12,g_edx);

    /* Inputs are stride/count pairs in large, medium, small order.
       The fixed pools are actually created in large, small, medium order. */
    g_eax=MEM32(sp+4);
    fc_frame_push(g_eax);
    fc_frame_push(g_ecx);
    mo_put(MO_LAST_INTERVAL,3);
    mo_put(MO_CURSOR,1);
    mo_call(0x436536,FC_ENTRY(fc_guest_poolcreate));
    g_edx=MEM32(sp+20);
    mo_drop(12);
    mo_put(MO_LARGE,g_eax);

    g_eax=MEM32(sp+24);
    fc_frame_push(2);
    fc_frame_push(g_edx);
    fc_frame_push(g_eax);
    mo_call(0x43654f,FC_ENTRY(fc_guest_poolcreate));
    g_ecx=MEM32(sp+12);
    g_edx=MEM32(sp+16);
    mo_drop(12);
    mo_put(MO_SMALL,g_eax);

    fc_frame_push(2);
    fc_frame_push(g_ecx);
    fc_frame_push(g_edx);
    mo_call(0x436568,FC_ENTRY(fc_guest_poolcreate));
    mo_drop(12);
    mo_put(MO_MEDIUM,g_eax);
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_esp+=4;
}

/* The archive is one-based. Zero means no picture. The out-of-range
   error deliberately preserves the guest's existing exit request. */
void fc_guest_imageat(void) {
    g_eax=mediaops_low(g_eax,mo_byte(MO_ACTIVE));
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    if ((uint8_t)g_eax && (g_esi=MEM32(g_esp+12)) && (g_edi=MEM32(g_esp+16))) {
        uint32_t count=mo_word(g_esi);
        player_sub(g_edi,count);
        if (g_edi>count) {
            mo_call(0x414470,FC_ENTRY(fc_guest_cursorshow));
            g_eax=mo_word(MO_WINDOW);
            fc_frame_push(16);
            fc_frame_push(0x48af4c);
            fc_frame_push(0x48af38);
            fc_frame_push(g_eax);
            mo_service(0x414487,MO_MESSAGE);
            fc_frame_push(UINT32_MAX);
            mo_call(0x41448f,FC_ENTRY(fc_guest_processexit));
            mo_drop(4);
        }
        g_ecx=mo_word(g_esi+4);
        g_eax=mo_word(mediaops_image_slot(g_ecx,g_edi));
    } else {
        g_eax=0;
        player_test(0);
    }
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_esp+=4;
}

/* The 140-byte local packet holds the saved natural height, base flags,
   source and destination RECTs, and a 100-byte DDBLTFX. All three are
   guest addresses handed to existing OS and DirectDraw services. */
enum { MO_HEIGHT=16, MO_WAIT=20, MO_SOURCE=24, MO_DEST=40, MO_EFFECT=56 };

static void mo_rectangles(uint32_t frame,uint32_t sp) {
    g_esi=mo_word(MO_BACK);
    if (!MEM8(sp+8)) g_esi=mo_word(MO_FRONT);
    g_edx=MEM32(sp+20);
    g_ecx=25;
    g_eax=0;
    g_edi=frame+MO_EFFECT;
    mo_zero(0x414645,4);
    g_edi=MEM32(sp+4);
    MEM32(frame+MO_EFFECT)=100;

    g_eax=mo_word(g_edi+28);
    g_ebp=mo_word(g_edi+24);
    MEM32(frame+MO_HEIGHT)=g_eax;
    if (!g_edx) g_edx=g_ebp;
    g_ebx=MEM32(sp+24);
    if (!g_ebx) g_ebx=g_eax;
    g_eax=MEM32(sp+12)+mo_word(MO_ORIGIN_X);
    g_ecx=MEM32(sp+16)+mo_word(MO_ORIGIN_Y);
    g_edx+=g_eax;
    player_add(g_ebx,g_ecx);
    g_ebx+=g_ecx;
    fc_frame_push(g_ebx);
    g_ebx=mo_word(MO_RECT);
    fc_frame_push(g_edx);
    fc_frame_push(g_ecx);
    fc_frame_push(g_eax);
    g_eax=frame+MO_DEST;
    fc_frame_push(g_eax);
    mo_cached(0x4146a2);

    g_ecx=MEM32(frame+MO_HEIGHT);
    g_edx=frame+MO_SOURCE;
    fc_frame_push(g_ecx);
    fc_frame_push(g_ebp);
    fc_frame_push(0);
    fc_frame_push(0);
    fc_frame_push(g_edx);
    mo_cached(0x4146b3);
    uint32_t keyed=mo_byte(g_edi+40);
    if (keyed&1) {
        g_ebp=mediaops_flags(mo_byte(g_edi+42));
        player_test(g_ebp);
    } else {
        fc_frame_test8(keyed,1);
        g_ebp=MEM32(frame+MO_WAIT);
    }
}

/* Restore both surfaces on every lost result, including the last
   failure. Restore can change the next receiver or method. */
static int mo_blit(uint32_t frame) {
    const uint32_t lost=0x887601c2;
    g_ebx=1;
    for (;;) {
        g_ecx=mo_word(g_esi);
        g_edx=frame+MO_EFFECT;
        fc_frame_push(g_edx);
        g_edx=mo_word(g_edi+12);
        fc_frame_push(g_ebp);
        fc_frame_push(frame+MO_SOURCE);
        g_eax=frame+MO_DEST;
        fc_frame_push(g_edx);
        fc_frame_push(g_eax);
        fc_frame_push(g_esi);
        mo_service(0x4146f7,g_ecx+20);
        if (g_eax!=lost) return g_eax==0;

        player_sub(g_eax,lost);
        g_ecx=mo_word(g_esi);
        fc_frame_push(g_esi);
        mo_service(0x414708,g_ecx+108);
        g_eax=mo_word(g_edi+12);
        fc_frame_push(g_eax);
        g_edx=mo_word(g_eax);
        mo_service(0x414711,g_edx+108);
        if (!g_ebx) return 0;
        player_flags(FK_DEC,g_ebx,1,0);
        --g_ebx;
        if ((int32_t)g_ebx<0) return 1;
    }
}

void fc_guest_blitimage(void) {
    uint32_t sp=g_esp;
    g_esp-=140;
    g_eax=mediaops_low(g_eax,mo_byte(MO_SUSPENDED));
    fc_frame_push(g_ebx);
    fc_frame_push(g_ebp);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    uint32_t frame=g_esp;
    MEM32(frame+MO_WAIT)=0x01000000;
    int success=0;
    if (!(uint8_t)g_eax && mo_byte(MO_ACTIVE)) {
        mo_rectangles(frame,sp);
        success=mo_blit(frame);
    }
    g_eax=mediaops_low(g_eax,success);
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_ebp=fc_frame_pop();
    g_ebx=fc_frame_pop();
    mo_drop(140);
    g_esp+=4;
}

void fc_guest_speechmatchescurrent(void) {
    g_eax=mo_word(STREAM_ID);
    fc_frame_push(g_eax);
    mo_call(0x4170e6,FC_ENTRY(fc_guest_speechmatches));
    mo_drop(4);
    g_esp+=4;
}

static void mo_interrupt(void) {
    g_eax=mediaops_low(g_eax,mo_byte(STREAM_STOPPED));
    fc_frame_test8(g_eax,g_eax);
    if (!(uint8_t)g_eax) {
        mo_put_byte(STREAM_STOPPED,1);
        mo_call(0x417250,FC_ENTRY(fc_guest_speechstop));
        uint32_t flags=mo_byte(STREAM_STATE);
        mo_put(STREAM_DEADLINE,0);
        mo_put_byte(STREAM_REPLACE_SPEECH,0);
        g_eax=mediaops_low(g_eax,fc_speech_interrupted(flags));
        fc_frame_test8(g_eax,g_eax);
        mo_put(STREAM_LAST_FRAME,UINT32_MAX);
        mo_put_byte(STREAM_STATE,g_eax);
    }
    g_esp+=4;
}
void fc_guest_interruptspeech(void) { mo_interrupt(); }
void fc_guest_interruptunlessheld(void) {
    g_eax=mediaops_low(g_eax,MEM8(g_esp+4));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) g_esp+=4;
    else {
        FC_MEDIAOPS_RESUME(0x417240);
        mo_interrupt();
    }
}

void fc_guest_deletegdiobjects(void) {
    g_eax=mo_word(MO_OBJECT_COUNT);
    fc_frame_push(g_esi);
    g_esi=0;
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        fc_frame_push(g_edi);
        fc_frame_push(g_ebx);
        g_ebx=mo_word(MO_DELETE);
        g_edi=MO_OBJECTS;
        do {
            g_eax=mo_word(g_edi);
            fc_frame_push(g_eax);
            mo_cached(0x41784c);
            g_eax=mo_word(MO_OBJECT_COUNT);
            ++g_esi;
            g_edi+=8;
            player_sub(g_esi,g_eax);
        } while ((int32_t)g_esi<(int32_t)g_eax);
        g_ebx=fc_frame_pop();
        g_edi=fc_frame_pop();
    }
    mo_put(MO_OBJECT_COUNT,0);
    g_esi=fc_frame_pop();
    g_esp+=4;
}
