/* Windows launch, application loop, and the saved exception-frame exit.
   All pointers and visible calls are guest-side, including both movie loops.
   Installed software selection is kept out of the stock PC controls. */
#include "rewrite_startupsvc_frame.h"

enum {
    SU_PLAY=0x486248, SU_SOFTWARE=0x4863ec, SU_QUIT_MOVIE=0x48c894,
    SU_GLIDE_NAME=0x48c8e4, SU_DEFAULT_ARCHIVE=0x48c91c,
    SU_SPLASH=0x499a7c, SU_CLOSING=0x499a9c,
    SU_WINDOW=0x4a0054, SU_INSTANCE=0x4a005c, SU_SAVED_WINDOW=0x4a0060,
    SU_STARTED=0x4c987c, SU_MEMORY=0x4c9888, SU_CLOSED=0x4c988c,
    SU_ARCHIVE=0x4cdb00, SU_VIEW_WIDTH=0x511d18, SU_VIEW_HEIGHT=0x511d1c,
    SU_USER_BUFFER=0x511e48, SU_BUFFERS_READY=0x511e50, SU_PLAYERS=0x511f50,
    SU_SESSION=0x511f80, SU_SECOND_BUFFER=0x511f84, SU_FIRST_BUFFER=0x511f88,
    SU_BACKEND=0x511f90, SU_DEVICE_DEFAULT=0x511f94, SU_GLIDE=0x511fa4,
    SU_PHASE=0x511fb8, SU_DRIVER=0x511fe4, SU_WINDOWED=0x512064,
    SU_CONTROLS=0x514444, SU_MESSAGE=0x51464c, SU_SHOW=0x51465c, SU_INVALIDATE=0x5146e4
};

void fc_guest_winfilter(void) {
    g_eax=1;
    g_esp+=4;
}

/* Both normal application shutdown and the SEH handler return through
   the same 16-byte-cleanup epilogue. Media cancellation never entered
   the guarded scope and must skip the scope-level store. */
static void su_restore(uint32_t frame,int leave_scope) {
    if (leave_scope) MEM32(g_ebp-4)=UINT32_MAX;
    g_eax=0;
    player_test(0);
    g_ecx=MEM32(g_ebp-16);
    su_put(FS_BASE,g_ecx);
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebx=MEM32(frame+8);
    g_esp=g_ebp;
    g_ebp=MEM32(g_esp);
    g_esp+=24;
}

void fc_guest_winunwind(void) {
    const uint32_t frame=MEM32(g_ebp-24);
    g_esp=frame;
    g_ebx=0;
    player_test(0);
    uint32_t hardware=su_byte(SU_GLIDE);
    su_compare_byte(hardware,0);
    if (!hardware) {
        hardware=su_byte(SU_DRIVER);
        su_compare_byte(hardware,0);
    }
    if (hardware) SU_NOARGS(frame,0x45ac88,FC_ENTRY(fc_guest_displaypause));
    SU_NOARGS(frame,0x45ac8d,FC_ENTRY(fc_guest_displayclose));
    su_restore(frame,1);
}

static uint32_t su_enter(void) {
    uint32_t bp=g_esp-4;
    uint32_t frame=bp-0x248;
    MEM32(bp)=g_ebp;
    g_ebp=bp;
    MEM32(bp-4)=UINT32_MAX;
    MEM32(bp-8)=0x484698;
    MEM32(bp-12)=0x478ae8;
    g_eax=su_word(FS_BASE);
    MEM32(bp-16)=g_eax;
    su_put(FS_BASE,bp-16);
    MEM32(frame+8)=g_ebx;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_esp=frame;
    MEM32(bp-24)=frame;
    g_ebx=0;
    player_test(0);
    su_store_byte(SU_GLIDE,g_ebx);
    return frame;
}

static int su_media(uint32_t frame) {
    su_method(0x45aac1,SU_CONTROLS,0);
    SU_NOARGS(frame,0x45aac7,FC_ENTRY(fc_guest_mediarefresh));
    player_test(g_eax);
    if (g_eax) return 1;
    g_esi=su_word(SU_MESSAGE);
    do {
        g_eax=su_word(SU_WINDOW);
        SU_CACHED(frame,0x45aae8,g_esi,g_eax,0x48c924,0x486900,1);
        player_sub(g_eax,2);
        if (g_eax==2) return 0;
        SU_NOARGS(frame,0x45aaf3,FC_ENTRY(fc_guest_mediarefresh));
        player_test(g_eax);
    } while (!g_eax);
    return 1;
}

static int su_resources(uint32_t frame) {
    MEM32(g_ebp-4)=g_ebx;
    SU_NOARGS(frame,0x45aaff,FC_ENTRY(fc_guest_initsession));
    g_ecx=su_word(SU_DEFAULT_ARCHIVE);
    su_put(SU_ARCHIVE,g_ecx);
    g_edx=su_low(g_edx,su_byte(SU_DEFAULT_ARCHIVE+4));
    su_store_byte(SU_ARCHIVE+4,g_edx);
    SU_NOARGS(frame,0x45ab1c,FC_ENTRY(fc_guest_readerstart));
    SU_NOARGS(frame,0x45ab21,FC_ENTRY(fc_guest_movieinit));
    SU_CALL(frame,0x45ab2b,FC_ENTRY(fc_guest_registerexit),0x45b0f0);
    su_put(SU_PLAYERS,1);
    SU_CALL(frame,0x45ab42,FC_ENTRY(fc_guest_heaprequest),244);
    su_put(SU_SESSION,g_eax);
    SU_CALL(frame,0x45ab54,FC_ENTRY(fc_guest_heaprequest),400);
    su_put(SU_USER_BUFFER,g_eax);
    SU_CALL(frame,0x45ab66,FC_ENTRY(fc_guest_heaprequest),128);
    su_put(SU_FIRST_BUFFER,g_eax);
    SU_CALL(frame,0x45ab78,FC_ENTRY(fc_guest_heaprequest),128);
    su_put(SU_SECOND_BUFFER,g_eax);
    su_store_byte(SU_BUFFERS_READY,1);
    SU_NOARGS(frame,0x45ab8c,FC_ENTRY(fc_guest_arenainit));
    uint32_t available=su_word(SU_MEMORY);
    player_sub(available,g_ebx);
    if (available!=g_ebx) return 1;
    SU_CALL(frame,0x45aba2,FC_ENTRY(fc_guest_consoleformat),0x48c8f8);
    return 0;
}

/* Return the exact comparison result and the last bytes held by the PC
   caller. The two comparisons use different destination registers. */
typedef struct { uint32_t result,key,last; } SuGroup;
static SuGroup su_group(uint32_t value,uint32_t key,uint8_t stop) {
    for (;;) {
        for (unsigned odd=0;odd<2;odd++) {
            uint8_t c=su_byte(value+odd);
            uint8_t k=su_byte(key+odd);
            SuPairStep step=su_name_step(c,k,stop,odd);
            if (step.finished) return (SuGroup){step.relation,key+step.advance,c};
        }
        value+=2;
        key+=2;
    }
}

static void su_device(uint32_t frame) {
    su_put(SU_DEVICE_DEFAULT,2);
    SU_NOARGS(frame,0x45acb8,FC_ENTRY(fc_guest_prefsload));
    SU_NOARGS(frame,0x45acbd,FC_ENTRY(fc_guest_bindingsload));
    SU_CALL(frame,0x45acc3,FC_ENTRY(fc_guest_backendname),g_ebx);
    g_edi=g_eax;
    MEM32(g_ebp-0x124)=g_edi;
    player_sub(g_edi,g_ebx);
    uint32_t mode=g_ebx;
    if (g_edi!=g_ebx) {
        SuGroup first=su_group(g_edi,SU_GLIDE_NAME,(uint8_t)g_ebx);
        g_eax=su_low(g_eax,first.last);
        g_edx=su_low(g_edx,first.last);
        g_esi=first.key;
        g_ecx=first.result;
        player_sub(g_ecx,g_ebx);
        if (g_ecx==g_ebx) {
        } else {
            SuGroup second=su_group(g_edi,SU_SOFTWARE,(uint8_t)g_ebx);
            g_edx=su_low(g_edx,second.last);
            g_ecx=su_low(g_ecx,second.last);
            g_esi=second.key;
            g_eax=second.result;
            player_sub(g_eax,g_ebx);
        }
    }
    su_put(SU_BACKEND,mode);
}

static void su_recovery(uint32_t frame) {
    SU_SELECT_DISPLAY(0x45adb6);
    SU_NOARGS(frame,0x45adb6,FC_ENTRY(fc_guest_recoveryset));
    g_eax=su_word(SU_BACKEND);
    player_flags(FK_DEC,g_eax,1,g_flag_cf);
    --g_eax;
    if (g_eax) {
        player_flags(FK_DEC,g_eax,1,g_flag_cf);
        --g_eax;
        su_store_byte(SU_GLIDE,g_ebx);
    }
    su_store_byte(SU_DRIVER,g_ebx);
}

static int su_launch(uint32_t frame) {
    SU_SELECT_DISPLAY(0x45adff);
    uint32_t mode=su_word(SU_BACKEND);
    player_sub(mode,g_ebx);
    if (su_positive(mode,g_ebx)) su_store_byte(SU_WINDOWED,1);
    g_edx=MEM32(g_ebp+8);
    su_put(SU_INSTANCE,g_edx);
    g_eax=g_ebp-0x118;
    SU_CALL(frame,0x45ae23,FC_ENTRY(fc_guest_bufferformat),g_eax,0x48c8c4);
    g_ecx=g_ebp-0x118;
    g_edx=su_word(SU_INSTANCE);
    SU_CALL(frame,0x45ae48,FC_ENTRY(fc_guest_openwindow),g_edx,0x45a340,g_ecx,SU_WIDTH,SU_HEIGHT);
    su_put(SU_WINDOW,g_eax);
    player_sub(g_eax,g_ebx);
    if (g_eax==g_ebx) return 0;
    SU_NOARGS(frame,0x45ae5d,FC_ENTRY(fc_guest_cursorshow));
    SU_NOARGS(frame,0x45ae62,FC_ENTRY(fc_guest_desktopsetup));
    player_test(g_eax);
    if (g_eax) return 0;
    SU_NOARGS(frame,0x45ae6f,FC_ENTRY(fc_guest_resolutionpick));
    SU_CALL(frame,0x45ae7b,FC_ENTRY(fc_guest_splashwait),g_ebx,3000,g_ebx);
    g_eax=su_word(SU_SPLASH);
    player_sub(g_eax,g_ebx);
    if (g_eax!=g_ebx) SU_CALL(frame,0x45ae8d,FC_ENTRY(fc_guest_bitmaprelease),g_eax);
    su_put(SU_SPLASH,g_ebx);
    g_eax=su_word(SU_WINDOW);
    SU_SLOT(frame,0x45aea3,SU_INVALIDATE,g_eax,g_ebx,g_ebx);
    SU_CALL(frame,0x45aeb3,FC_ENTRY(fc_guest_packetsetup),0x13a0,0x400);
    SU_CALL(frame,0x45aebe,FC_ENTRY(fc_guest_initdefaults),g_ebx,g_ebx,g_ebx);
    g_ecx=su_word(SU_SESSION);
    su_put(g_ecx+8,g_ebx);
    g_edx=su_word(SU_SESSION);
    su_put(g_edx+12,1);
    SU_NOARGS(frame,0x45aedc,FC_ENTRY(fc_guest_audioopen));
    SU_NOARGS(frame,0x45aee1,FC_ENTRY(fc_guest_inputsetup));
    SU_NOARGS(frame,0x45aee6,FC_ENTRY(fc_guest_menuinit));
    SU_CALL(frame,0x45aeec,FC_ENTRY(fc_guest_displayfill),g_ebx);
    su_put(SU_QUIT_MOVIE,g_ebx);
    SU_CALL(frame,0x45af0d,FC_ENTRY(fc_guest_requestmovie),0x48c8b8,g_ebx,g_ebx,
            SU_MOVIE_OFFSET,SU_WIDTH,SU_MOVIE_HEIGHT);
    return 1;
}

static int su_frontend(uint32_t frame) {
    for (;;) {
        SU_NOARGS(frame,0x45af15,FC_ENTRY(fc_guest_movieactive));
        su_test_al();
        if (!(uint8_t)g_eax) break;
        SU_NOARGS(frame,0x45af1e,FC_ENTRY(fc_guest_pumpmessages));
        su_compare_byte(g_eax,1);
        if ((uint8_t)g_eax==1) SU_CALL(frame,0x45af29,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);
    }
    SU_CALL(frame,0x45af46,FC_ENTRY(fc_guest_requestmovie),0x48c8ac,g_ebx,g_ebx,
            SU_MOVIE_OFFSET,SU_WIDTH,SU_MOVIE_HEIGHT);
    SU_NOARGS(frame,0x45af4e,FC_ENTRY(fc_guest_frontend));
    MEM32(g_ebp-0x23c)=g_eax;
    player_sub(g_eax,5);
    if (g_eax==5) return 0;
    su_store_byte(SU_STARTED,1);
    return 1;
}

static void su_missions(uint32_t frame) {
    for (;;) {
        uint32_t play=su_byte(SU_PLAY);
        su_compare_byte(play,g_ebx);
        if (play==(uint8_t)g_ebx) return;
        uint32_t pending=su_byte(SU_ARCHIVE);
        su_compare_byte(pending,g_ebx);
        if (pending!=(uint8_t)g_ebx)
            SU_CALL(frame,0x45af82,FC_ENTRY(fc_guest_runmission),SU_ARCHIVE);
        SU_NOARGS(frame,0x45af8a,FC_ENTRY(fc_guest_missionresult));
        su_test_al();
        if (!(uint8_t)g_eax) {
            /* Replay can clear the queued archive during a PA reload. */
            pending=su_byte(SU_ARCHIVE);
            su_compare_byte(pending,g_ebx);
            if (su_archive_retry(g_eax,pending,g_ebx)) continue;
        }
        su_put(SU_PHASE,g_ebx);
        SU_NOARGS(frame,0x45afa1,FC_ENTRY(fc_guest_frontend));
        player_sub(g_eax,5);
        if (g_eax==5) su_store_byte(SU_PLAY,g_ebx);
    }
}

enum { SU_FINISH, SU_PENDING_RESTORE, SU_OUTRO_START, SU_OUTRO_POLL };
static void su_close(uint32_t frame,unsigned start) {
    switch (start) {
    case SU_PENDING_RESTORE:goto restore;
    case SU_OUTRO_START:goto movie;
    case SU_OUTRO_POLL:goto poll;
    }
    su_put(SU_PHASE,5);
    su_store_byte(SU_CLOSING,1);
    uint32_t width=su_word(SU_VIEW_WIDTH);
    player_sub(width,SU_WIDTH);
    if (width==SU_WIDTH) {
        uint32_t height=su_word(SU_VIEW_HEIGHT);
        player_sub(height,SU_HEIGHT);
        if (height==SU_HEIGHT) {
            g_eax=su_low(g_eax,su_byte(SU_WINDOWED));
            uint32_t choice=su_byte(SU_SAVED_WINDOW);
            su_compare_byte(choice,g_eax);
            if (choice==(uint8_t)g_eax) goto movie;
            /* With matching dimensions, the current flag remains in AL. */
            MEM32(frame-4)=1;
            goto restore;
        }
    }
    MEM32(frame-4)=1;
    g_eax=su_low(g_eax,su_byte(SU_SAVED_WINDOW));
restore: {
    /* Live 45abeb has already pushed the fifth argument. */
    const uint32_t size[]={SU_WIDTH,SU_HEIGHT,SU_DEPTH,g_eax};
    su_call(frame-4,0x45abf8,FC_ENTRY(fc_guest_displaysetup),size,4,5);
}
movie:
    SU_CALL(frame,0x45ac01,FC_ENTRY(fc_guest_displayfill),g_ebx);
    su_put(SU_QUIT_MOVIE,g_ebx);
    SU_CALL(frame,0x45ac22,FC_ENTRY(fc_guest_requestmovie),0x48c8ec,g_ebx,g_ebx,
            SU_MOVIE_OFFSET,SU_WIDTH,SU_MOVIE_HEIGHT);
poll:
    for (;;) {
        SU_NOARGS(frame,0x45ac2a,FC_ENTRY(fc_guest_movieactive));
        su_test_al();
        if (!(uint8_t)g_eax) break;
        SU_NOARGS(frame,0x45ac33,FC_ENTRY(fc_guest_pumpmessages));
        su_compare_byte(g_eax,1);
        if ((uint8_t)g_eax==1) {
            su_store_byte(SU_CLOSING,g_ebx);
            SU_CALL(frame,0x45ac44,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);
        }
    }
    g_ecx=su_word(SU_WINDOW);
    SU_SLOT(frame,0x45ac56,SU_SHOW,g_ecx,g_ebx);
    SU_NOARGS(frame,0x45ac5c,FC_ENTRY(fc_guest_deletegdiobjects));
    su_put(SU_CLOSED,1);
    su_restore(frame,1);
}

enum { SU_CONFIGURE, SU_RECOVER, SU_BIND, SU_INTRO, SU_PLAY_NEXT };
static void su_continue(unsigned phase) {
    uint32_t frame=g_esp;
    if (phase<=SU_CONFIGURE) su_device(frame);
    if (phase<=SU_RECOVER) su_recovery(frame);
    if ((phase>SU_BIND || su_launch(frame)) && (phase>SU_INTRO || su_frontend(frame)))
        su_missions(frame);
    su_close(frame,SU_FINISH);
}

void fc_guest_winmain(void) {
    uint32_t frame=su_enter();
    if (!su_media(frame)) {
        su_restore(frame,0);
        return;
    }
    if (su_resources(frame)) su_continue(SU_CONFIGURE);
    else su_close(frame,SU_FINISH);
}

void fc_guest_resume_winmain_0(void) { su_close(g_esp,SU_FINISH); }
void fc_guest_resume_winmain_1(void) { su_close(g_esp+4,SU_PENDING_RESTORE); }
void fc_guest_resume_winmain_2(void) { su_close(g_esp,SU_OUTRO_START); }
void fc_guest_resume_winmain_3(void) { su_close(g_esp,SU_OUTRO_POLL); }
void fc_guest_resume_winmain_4(void) { su_restore(g_esp,1); }
void fc_guest_resume_winmain_5(void) { su_restore(g_esp,0); }
void fc_guest_resume_winmain_6(void) { su_continue(SU_CONFIGURE); }
void fc_guest_resume_winmain_7(void) { su_continue(SU_RECOVER); }
void fc_guest_resume_winmain_8(void) { su_continue(SU_BIND); }
void fc_guest_resume_winmain_9(void) { su_continue(SU_INTRO); }
void fc_guest_resume_winmain_10(void) { su_continue(SU_PLAY_NEXT); }
