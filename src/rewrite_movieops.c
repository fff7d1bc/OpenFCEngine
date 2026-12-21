/* Installed movie services. A successful file check still routes through
   the existing host player, including the Help and missing-file paths.
   No creation of a legacy graph occurs in this module. */
#include "rewrite_movieops_frame.h"

enum {
    MV_EXTRA=0x499738, MV_GRAPH=0x49973c, MV_CONTROL=0x499740, MV_EVENTS=0x499744,
    MV_VIDEO=0x499748, MV_FLAGS=0x499750, MV_WINDOW=0x4a0054, MV_BINARY_READ=0x4867d4,
    MV_INITIALIZE=0x51475c, MV_UNINITIALIZE=0x514760, MV_SLEEP=0x51449c, MV_SOUND=0x51473c,
    MV_INVALIDATE=0x5146e4, MV_ERROR_MODE=0x5144c0, MV_DRIVES=0x5144c4, MV_VOLUME=0x5144a0
};

void fc_guest_movieinit(void) {
    mv_push(g_esi);
    g_esi=0;
    player_test(0);
    mv_push(0);
    mv_service(0x4085f4,MV_INITIALIZE);
    /* Even a failed initialization clears these five slots. Audio and the
       active latch have different lifetime and stay as they were. */
    mv_put(MV_EXTRA,0);
    mv_put(MV_GRAPH,0);
    mv_put(MV_CONTROL,0);
    mv_put(MV_EVENTS,0);
    mv_put(MV_VIDEO,0);
    g_esi=mv_pop();
    g_esp+=4;
}

/* Load the next candidate before clearing the previous slot. A callback
   can change any later receiver, including Video during Hide. The two
   callers alternate the ECX/EDX register assignment in opposite phases. */
static void mv_release(int terminal,unsigned start) {
    static const uint32_t slots[]={MV_VIDEO,MV_EXTRA,MV_GRAPH,MV_CONTROL,MV_EVENTS};
    static const uint32_t calls[][5]={
        {0x40864e,0x408663,0x408678,0x40868d,0x4086a2},
        {0x408785,0x40879a,0x4087af,0x4087c4,0x4087d9}
    };
    for (unsigned i=start;i<5;i++) {
        g_eax=mv_word(slots[i]);
        if (i) mv_put(slots[i-1],0);
        player_sub(g_eax,0);
        if (!g_eax) continue;
        uint32_t table=mv_word(g_eax);
        if ((i+terminal)&1) g_edx=table;
        else g_ecx=table;
        mv_push(g_eax);
        mv_service(calls[terminal][i],table+8);
    }
    if (terminal) g_eax=mv_word(MV_FLAGS);
    mv_put(MV_EVENTS,0);
}

void fc_guest_movieshutdown(void) {
    g_eax=mv_word(MV_CONTROL);
    mv_push(g_esi);
    g_esi=0;
    player_sub(g_eax,0);
    if (g_eax) {
        g_ecx=mv_word(g_eax);
        mv_push(g_eax);
        mv_service(0x40862f,g_ecx+36);
    }
    g_eax=mv_word(MV_VIDEO);
    player_sub(g_eax,0);
    unsigned start=g_eax?0:1;
    if (!start) {
        g_edx=mv_word(g_eax);
        mv_push(0);
        mv_push(g_eax);
        mv_service(0x40863f,g_edx+76);
    }
    mv_release(0,start);
    mv_service(0x4086ab,MV_UNINITIALIZE);
    g_esi=mv_pop();
    g_esp+=4;
}

void fc_guest_movieactive(void) {
    uint32_t control=mv_word(MV_CONTROL);
    uint32_t latch=control?mv_byte(MV_FLAGS):0;
    g_eax=movieops_active(control,latch);
    mv_test8(latch,control?1:0);
    g_esp+=4;
}

/* Stop and collapse the old video rectangle. A terminal event also hides
   and releases the graph. Explicit stop does neither of these. */
static void mv_stop(int terminal) {
    g_ecx=mv_word(g_eax);
    mv_push(g_eax);
    mv_service(terminal?0x408758:0x408abc,g_ecx+36);
    g_eax=mv_word(MV_VIDEO);
    mv_push(0);
    mv_push(0);
    mv_push(0);
    g_edx=mv_word(g_eax);
    mv_push(0);
    mv_push(g_eax);
    mv_service(terminal?0x408767:0x408acf,g_edx+156);
    if (terminal) {
        g_eax=mv_word(MV_VIDEO);
        mv_push(0);
        mv_push(g_eax);
        g_ecx=mv_word(g_eax);
        mv_service(0x408776,g_ecx+76);
        mv_release(1,0);
    } else g_eax=mv_word(MV_FLAGS);
    mv_test8(g_eax,0xfe);
    g_eax&=~1u;
    mv_put(MV_FLAGS,g_eax);
}

void fc_guest_stopmovie(void) {
    g_eax=mv_word(MV_CONTROL);
    player_test(g_eax);
    if (g_eax) mv_stop(0);
    g_esp+=4;
}

void fc_guest_drainmovieevents(void) {
    const uint32_t code=g_esp-12,first=g_esp-4,second=g_esp-8;
    player_sub(g_esp,12);
    g_esp-=12;
    mv_push(g_esi);
    mv_call(0x4086c4,FC_ENTRY(fc_guest_movieactive));
    mv_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        g_esi=0;
        player_test(0);
        for (uint32_t poll=0x4086eb;;poll=0x408744) {
            g_eax=mv_word(MV_EVENTS);
            mv_push(0);                         /* Zero timeout. */
            mv_push(second);
            g_ecx=mv_word(g_eax);
            mv_push(first);
            g_edx=code;
            mv_push(code);
            mv_push(g_eax);
            mv_service(poll,g_ecx+32);
            player_test(g_eax);
            if ((int32_t)g_eax<0) break;

            /* Free all event parameters first, including completion and
               abort. An error notification (3) does not stop the drain. */
            g_eax=mv_word(MV_EVENTS);
            mv_push(MEM32(second));
            g_ecx=mv_word(g_eax);
            mv_push(MEM32(first));
            g_edx=MEM32(code);
            mv_push(g_edx);
            mv_push(g_eax);
            mv_service(0x40870d,g_ecx+48);
            g_eax=MEM32(code);
            if (movieops_terminal(g_eax)) {
                player_sub(g_eax,g_eax);
                g_eax=mv_word(MV_CONTROL);
                mv_stop(1);
                break;
            }
            player_sub(g_eax,5);
            if (g_eax==5) {
                mv_push(0);
                mv_call(0x408724,FC_ENTRY(fc_guest_displayfill));
                mv_drop(4);
            }
        }
    }
    g_esi=mv_pop();
    mv_drop(12);
    g_esp+=4;
}

static void mv_request_path(uint32_t site,unsigned root) {
    mv_push(g_edi);
    mv_push(root);
    mv_call(site,FC_ENTRY(fc_guest_datapath));
    mv_drop(8);
    g_esi=g_eax;
}
static void mv_open_movie(uint32_t site) {
    mv_push(MV_BINARY_READ);
    mv_push(g_esi);
    mv_call(site,FC_ENTRY(fc_guest_streamopen));
    mv_drop(8);
    player_test(g_eax);
}
void fc_guest_requestmovie(void) {
    uint32_t sp=g_esp;
    player_sub(sp,552);
    g_esp-=552;
    mv_push(g_esi);
    mv_push(g_edi);
    g_edi=MEM32(sp+4);
    mv_request_path(0x408812,2);
    mv_push(200);
    mv_service(0x408821,MV_SLEEP);
    mv_push(0);
    mv_push(0);
    mv_push(0);
    mv_service(0x40882d,MV_SOUND);
    mv_open_movie(0x408839);
    if (!g_eax) {
        mv_request_path(0x408848,4);
        mv_open_movie(0x408858);
    }
    uint32_t path=0;
    if (g_eax) {
        mv_push(g_eax);
        mv_call(0x408869,FC_ENTRY(fc_guest_streamclose));
        mv_drop(4);
        path=g_esi;
    }

    /* Deployed seam after closing the hit or exhausting both paths. The
       host consumes guest pointers and the unmodified caller rectangle.
       The unused style at sp+8 belongs to the retired graph path. */
    unsigned file=g_edi,x=MEM32(sp+12),y=MEM32(sp+16),w=MEM32(sp+20),h=MEM32(sp+24);
    fc_movie_request(path,file,x,y,w,h);
    g_eax=mv_word(MV_WINDOW);
    mv_push(0);
    mv_push(0);
    mv_push(g_eax);
    mv_service(0x408a99,MV_INVALIDATE);
    g_edi=mv_pop();
    g_esi=mv_pop();
    mv_drop(552);
    g_esp+=4;
}

/* The installed executable keeps the drive-mask loop but forces ".\\"
   on its first populated bit. The volume query and label byte read still
   occur, even on a failed lookup. The CD's full label test is not live. */
void fc_guest_findmediaroot(void) {
    uint32_t sp=g_esp;
    player_sub(sp,280);
    g_esp-=280;
    mv_push(g_ebx);
    mv_push(g_ebp);
    mv_push(g_esi);
    mv_push(g_edi);
    const uint32_t frame=g_esp;
    const uint32_t path=frame+20,found=frame+24,volume=frame+36;
    mv_push(1);
    mv_service(0x4094ec,MV_ERROR_MODE);
    g_ebx=0;
    player_test(0);
    MEM32(frame+32)=g_eax;
    MEM32(path)=0x005c3a00;
    mv_service(0x40950a,MV_DRIVES);
    g_ebp=MEM32(sp+8);
    g_edi=g_eax;
    MEM32(frame+28)=g_edi;
    MEM8(volume)=0;
    mv_put_byte(g_ebp,0);
    MEM8(found)=0;
    MEM8(frame+19)='A';
    for (;;) {
        player_sub(g_edi,0);
        if (!g_edi) break;
        g_eax=g_edi&1;
        if (g_eax) {
            mv_cmp8(g_eax,1);
            g_ecx=movieops_low(g_ecx,MEM8(frame+19));
            g_edx=path;
            MEM8(found)=(uint8_t)g_ecx;
            MEM32(path)=0x5c2e;
            for (unsigned i=0;i<5;i++) mv_push(0);
            g_eax=volume;
            mv_push(260);
            g_ecx=path;
            mv_push(g_eax);
            mv_push(g_ecx);
            mv_service(0x409572,MV_VOLUME);
            g_esi=MEM32(sp+4);
            g_edx=movieops_low(g_edx,MEM8(volume));
            (void)mv_byte(g_esi);
            MEM8(found)=1;

            unsigned length=1;
            while (MEM8(path+length-1)) ++length;
            g_eax=length;
            g_esi=path;
            g_edi=g_ebp;
            g_ecx=movieops_copy_count(length,4);
            mv_copy(0x4095d1,4);
            g_ecx=movieops_copy_count(length,1);
            mv_copy(0x4095d8,1);
            g_edi=MEM32(frame+28);
            mv_put_byte(g_ebp+2,0);
        }
        g_ecx=movieops_low(g_ecx,MEM8(frame+19)+1);
        g_eax=movieops_low(g_eax,MEM8(found));
        g_edi>>=1;
        mv_cmp8(g_eax,0);
        MEM32(frame+28)=g_edi;
        MEM8(frame+19)=(uint8_t)g_ecx;
        if ((uint8_t)g_eax) break;
    }
    g_ecx=MEM32(frame+32);
    mv_push(g_ecx);
    mv_service(0x409602,MV_ERROR_MODE);
    if (!MEM8(found)) mv_put_byte(g_ebp,0);
    g_eax=MEM8(found);
    g_edi=mv_pop();
    g_esi=mv_pop();
    g_ebp=mv_pop();
    g_ebx=mv_pop();
    mv_drop(280);
    g_esp+=4;
}
