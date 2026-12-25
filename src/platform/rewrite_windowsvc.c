/* The guest calls DefWindowProcA on selected paths, including some
   messages it processed. Preserve its return value and the callback's
   original stack even when focus changes while the display is idle. */
#include "core/play_session.h"
#include "rewrite_windowsvc_frame.h"
#include "ui/rewrite_front_wait.h"

enum {
    WV_DISPLAY=0x48c890, WV_COLOR=0x48c894, WV_SPLASH_FILE=0x48c8a0,
    WV_DEFAULT_NAME=0x48c95c, WV_SURFACE=0x499a7c, WV_MENU=0x499a9c,
    WV_DEVICE_EVENT=0x49fc70, WV_WINDOW=0x4a0054, WV_FULLSCREEN=0x4a0060,
    WV_FOCUS=0x4c9874, WV_TIMER_ID=0x4c9878, WV_SKIP=0x4c9880, WV_CLOSING=0x4c988c,
    WV_USER_BUFFER=0x511e48, WV_SESSION=0x511f80, WV_SECOND_BUFFER=0x511f84,
    WV_FIRST_BUFFER=0x511f88, WV_BACKEND=0x511fa4, WV_STAGE=0x511fb8,
    WV_DRIVER=0x511fe4, WV_SET_TIMER=0x514638, WV_KILL_TIMER=0x514640,
    WV_SET_ACTIVE=0x514680, WV_FOREGROUND=0x514684, WV_POST=0x514688,
    WV_VALIDATE=0x51468c, WV_DEFAULT=0x514698, WV_POST_QUIT=0x51469c
};

/* The archive accessor takes no arguments. The PC caller has already
   stacked the image index, and sometimes five more arguments for a blit.
   The lookup adds the archive pointer, then consumes two words. */
static void wv_lookup(uint32_t frame,uint32_t index,uint32_t archive_site,uint32_t lookup_site) {
    MEM32(frame-4)=index;
    WV_NOARGS(frame-4,archive_site,FC_ENTRY(fc_guest_menuatlas));
    wv_call(frame-4,lookup_site,FC_ENTRY(fc_guest_imageat),&g_eax,1,2);
}

/* The 14 independent continuations enter with ESI carrying the message,
   EDI and ESI saved in that order below the caller's four parameters. */
enum { WV_HWND=12, WV_WPARAM=20, WV_LPARAM=24 };
static void wv_return(uint32_t frame) {
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_esp=frame+28;
}
static void wv_consumed(uint32_t frame) {
    g_eax=0;
    player_test(0);
    wv_return(frame);
}
static void wv_forward(uint32_t frame,uint32_t site) {
    g_edx=MEM32(frame+WV_LPARAM);
    g_eax=MEM32(frame+WV_WPARAM);
    g_ecx=MEM32(frame+WV_HWND);
    WV_SLOT(frame,site,WV_DEFAULT,g_ecx,g_esi,g_eax,g_edx);
    wv_return(frame);
}
static void wv_destroy(uint32_t frame) {
    MEM32(frame-4)=0;
    g_esp=frame-4;
    wv_store_byte(WV_FOCUS,0);
    wv_method(0x45a371,WV_POST_QUIT);
    g_eax=wv_word(WV_TIMER_ID);
    player_test(g_eax);
    if (g_eax) {
        uint32_t timer=g_eax;
        g_eax=MEM32(frame+WV_HWND);
        WV_SLOT(frame,0x45a38a,WV_KILL_TIMER,g_eax,timer);
    }
    wv_consumed(frame);
}

static void wv_client_change(uint32_t frame,int size) {
    g_edi=MEM32(frame+WV_HWND);
    wv_call(frame,size?0x45a3f4:0x45a39c,FC_ENTRY(fc_guest_clientupdate),&g_edi,1,0);
    g_eax=wv_low(g_eax,wv_byte(WV_BACKEND));
    g_esp+=4;
    wv_compare_byte(g_eax,1);
    if (size) {
        g_eax=MEM32(frame+WV_LPARAM);
        g_ecx=MEM32(frame+WV_WPARAM);
        WV_SLOT(frame,0x45a43c,WV_DEFAULT,g_edi,g_esi,g_ecx,g_eax);
    } else {
        g_ecx=MEM32(frame+WV_LPARAM);
        g_edx=MEM32(frame+WV_WPARAM);
        WV_SLOT(frame,0x45a3e4,WV_DEFAULT,g_edi,g_esi,g_edx,g_ecx);
    }
    wv_return(frame);
}

static void wv_activate(uint32_t frame) {
    g_edi=MEM32(frame+WV_WPARAM);
    g_eax=wv_low(g_eax,wv_byte(WV_FULLSCREEN));
    g_edx=wv_active(g_edi);
    wv_test_al();
    wv_store_byte(WV_FOCUS,g_edx);
    if (!(uint8_t)g_eax) {
        g_edx=MEM32(frame+WV_LPARAM);
        g_eax=MEM32(frame+WV_HWND);
        WV_SLOT(frame,0x45a4cc,WV_DEFAULT,g_eax,g_esi,g_edi,g_edx);
    } else {
        uint32_t forward=0x45a4b5;
        WV_SELECT_DISPLAY(0x45a462);
        uint32_t primary=wv_byte(WV_BACKEND);
        wv_compare_byte(primary,1);
        g_eax=MEM32(frame+WV_LPARAM);
        g_ecx=MEM32(frame+WV_HWND);
        WV_SLOT(frame,forward,WV_DEFAULT,g_ecx,g_esi,g_edi,g_eax);
    }
    wv_return(frame);
}
static void wv_focus(uint32_t frame,uint32_t present) {
    wv_store_byte(WV_FOCUS,present);
    wv_consumed(frame);
}

/* Paint selects a persistent file surface with an optional overlay,
   an indexed image, or the movie/menu background. */
static void wv_paint_idle(uint32_t frame) {
    if ((int32_t)g_eax<0) {
        WV_NOARGS(frame,0x45a595,FC_ENTRY(fc_guest_movieactive));
        wv_test_al();
        if ((uint8_t)g_eax) {
            g_eax=wv_word(WV_COLOR);
            player_test(g_eax);
            if ((int32_t)g_eax>=0) {
                player_flags(FK_TEST,g_eax,65535,0);
                g_eax&=65535;
                WV_CALL(frame,0x45a5cb,FC_ENTRY(fc_guest_displayfill),g_eax);
                return;
            }
            g_eax=wv_low(g_eax,wv_byte(WV_MENU));
            wv_test_al();
            if ((uint8_t)g_eax) {
                WV_NOARGS(frame,0x45a5e3,FC_ENTRY(fc_guest_redrawmenu));
                return;
            }
        } else {
            uint32_t stage=wv_word(WV_STAGE);
            player_sub(stage,5);
            if (stage!=5) {
                g_eax=wv_low(g_eax,wv_byte(WV_MENU));
                wv_test_al();
                if ((uint8_t)g_eax) {
                    WV_NOARGS(frame,0x45a5b0,FC_ENTRY(fc_guest_redrawmenu));
                    return;
                }
            }
        }
    }
    WV_CALL(frame,0x45a5f1,FC_ENTRY(fc_guest_displayfill),0);
}
static void wv_paint(uint32_t frame) {
    g_ecx=MEM32(frame+WV_HWND);
    WV_SLOT(frame,0x45a4fa,WV_VALIDATE,g_ecx,0);
    WV_NOARGS(frame,0x45a500,FC_ENTRY(fc_guest_displaybars));
    g_eax=wv_word(WV_SURFACE);
    player_test(g_eax);
    if (g_eax) {
        WV_CALL(frame,0x45a519,FC_ENTRY(fc_guest_blitimage),g_eax,0,0,0,0,0);
        wv_lookup(frame,176,0x45a526,0x45a52c);
        player_test(g_eax);
        if (g_eax) WV_CALL(frame,0x45a549,FC_ENTRY(fc_guest_blitimage),g_eax,0,216,270,0,0);
        WV_NOARGS(frame,0x45a551,FC_ENTRY(fc_guest_drawprogress));
    } else {
        g_eax=wv_word(WV_DISPLAY);
        player_test(g_eax);
        if ((int32_t)g_eax>0) {
            const uint32_t pending[5]={0};
            wv_arguments(frame,pending,5);
            wv_lookup(frame-20,g_eax,0x45a577,0x45a57d);
            wv_call(frame-20,0x45a586,FC_ENTRY(fc_guest_blitimage),&g_eax,1,6);
        } else wv_paint_idle(frame);
    }
    wv_consumed(frame);
}

/* Keyboard and left-click use the same dismissal policy. Return the
   actual decision so the keyboard can fall through to DefWindowProcA. */
static int wv_skip_splash(void) {
    g_eax=wv_word(WV_DISPLAY);
    player_test(g_eax);
    if ((int32_t)g_eax<0) return 0;
    g_eax=wv_low(g_eax,wv_byte(WV_SKIP));
    wv_test_al();
    if (!(uint8_t)g_eax) return 0;
    wv_put(WV_DISPLAY,UINT32_MAX);
    return 1;
}
static void wv_key_down(uint32_t frame) {
    g_eax=wv_low(g_eax,wv_byte(WV_FULLSCREEN));
    g_esi=MEM32(frame+WV_WPARAM);
    wv_test_al();
    if ((uint8_t)g_eax) {
        if (wv_fullscreen_key(g_esi)) {
            wv_consumed(frame);
            return;
        }
        player_sub(g_esi,WV_ESCAPE);
    }
    WV_NOARGS(frame,0x45a65d,FC_ENTRY(fc_guest_movieactive));
    wv_test_al();
    if ((uint8_t)g_eax) {
        player_sub(g_esi,WV_SPACE);
        if (g_esi==WV_SPACE) {
            WV_NOARGS(frame,0x45a66b,FC_ENTRY(fc_guest_stopmovie));
            g_eax=wv_low(g_eax,wv_byte(WV_MENU));
            wv_test_al();
            if ((uint8_t)g_eax) WV_NOARGS(frame,0x45a67d,FC_ENTRY(fc_guest_redrawmenu));
            wv_consumed(frame);
            return;
        }
    }
    if (wv_skip_splash()) wv_consumed(frame);
    else {
        g_edx=MEM32(frame+WV_LPARAM);
        g_eax=MEM32(frame+WV_HWND);
        WV_SLOT(frame,0x45a6bc,WV_DEFAULT,g_eax,WV_KEYDOWN,g_esi,g_edx);
        wv_return(frame);
    }
}
static void wv_command(uint32_t frame,uint32_t message) {
    if (message==WV_SYSCOMMAND) {
        g_eax=wv_low(g_eax,wv_byte(WV_FULLSCREEN));
        uint32_t full=(uint8_t)g_eax;
        g_eax=MEM32(frame+WV_WPARAM);
        if (wv_suppress_command(g_eax,full)) {
            wv_consumed(frame);
            return;
        }
        player_sub(g_eax,WV_KEYMENU);
    } else {
        g_eax=MEM32(frame+WV_WPARAM);
        if (wv_system_key(g_eax)) {
            wv_consumed(frame);
            return;
        }
        player_sub(g_eax,message==WV_SYSKEYDOWN?WV_ALT:WV_ESCAPE);
    }
    uint32_t site=message==WV_SYSCOMMAND?0x45a788:message==WV_SYSKEYDOWN?0x45a73c:0x45a70b;
    g_ecx=MEM32(frame+WV_LPARAM);
    g_edx=MEM32(frame+WV_HWND);
    WV_SLOT(frame,site,WV_DEFAULT,g_edx,message,g_eax,g_ecx);
    wv_return(frame);
}
static void wv_timer(uint32_t frame) {
    g_eax=wv_word(WV_TIMER_ID);
    g_ecx=MEM32(frame+WV_WPARAM);
    player_sub(g_ecx,g_eax);
    if (g_ecx==g_eax) {
        uint32_t timer=g_eax;
        g_eax=MEM32(frame+WV_HWND);
        WV_SLOT(frame,0x45a7c0,WV_KILL_TIMER,g_eax,timer);
        wv_put(WV_DISPLAY,UINT32_MAX);
    }
    wv_consumed(frame);
}

static void wv_motion(uint32_t frame) {
    g_eax=wv_low(g_eax,wv_byte(WV_MENU));
    wv_test_al();
    if ((uint8_t)g_eax) {
        uint32_t xy=MEM32(frame+WV_LPARAM);
        g_eax=(uint16_t)xy;
        g_ecx=xy>>16;
        player_shift(g_ecx,(xy>>15)&1);
        WV_CALL(frame,0x45a7f4,FC_ENTRY(fc_guest_dispatchmenu),g_eax,g_ecx);
    }
    wv_consumed(frame);
}
static void wv_left_movie(uint32_t frame) {
    WV_NOARGS(frame,0x45a85e,FC_ENTRY(fc_guest_movieactive));
    wv_test_al();
    if ((uint8_t)g_eax) WV_NOARGS(frame,0x45a86b,FC_ENTRY(fc_guest_stopmovie));
    wv_consumed(frame);
}
static void wv_button(uint32_t frame,uint32_t site,uint32_t button,unsigned down) {
    g_eax=wv_low(g_eax,wv_byte(WV_MENU));
    wv_test_al();
    if ((uint8_t)g_eax) WV_CALL(frame,site,FC_ENTRY(fc_guest_menumouse),button,down);
    else if (button==1 && down) (void)wv_skip_splash();
    if (button==1 && down) wv_left_movie(frame);
    else wv_consumed(frame);
}
static void wv_window_message(uint32_t frame) {
    g_eax=g_esi-WV_DESTROY;
    player_sub(g_eax,6);
    if (g_eax<=6) wv_table(0x45a930+4*g_eax);
    switch (g_esi) {
    case WV_DESTROY: wv_destroy(frame); break;
    case WV_MOVE: wv_client_change(frame,0); break;
    case WV_SIZE: wv_client_change(frame,1); break;
    case WV_ACTIVATE: wv_activate(frame); break;
    case WV_SETFOCUS: wv_focus(frame,1); break;
    case WV_KILLFOCUS: wv_focus(frame,0); break;
    default: wv_forward(frame,0x45a923); break;
    }
}
static void wv_mouse_message(uint32_t frame) {
    g_eax=g_esi-WV_LEFTDOWN;
    player_sub(g_eax,7);
    if (g_eax<=7) wv_table(0x45a94c+4*g_eax);
    switch (g_esi) {
    case WV_LEFTDOWN: wv_button(frame,0x45a838,1,1); break;
    case WV_LEFTUP: wv_button(frame,0x45a888,1,0); break;
    case WV_RIGHTDOWN: wv_button(frame,0x45a8a4,4,1); break;
    case WV_RIGHTUP: wv_button(frame,0x45a8c0,4,0); break;
    case WV_MIDDLEDOWN: wv_button(frame,0x45a8dc,2,1); break;
    case WV_MIDDLEUP: wv_button(frame,0x45a8f8,2,0); break;
    default: wv_forward(frame,0x45a923); break;
    }
}

void fc_guest_windowproc(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_window_message(MEM32(g_esp+4),MEM32(g_esp+8));
#endif
    const uint32_t frame=g_esp-8;
    MEM32(frame+4)=g_esi;
    g_esi=MEM32(frame+16);
    MEM32(frame)=g_edi;
    g_esp=frame;
    switch (g_esi) {
    case WV_PAINT:
        player_sub(g_esi,WV_PAINT);
        wv_paint(frame);
        return;
    case WV_ACTIVATEAPP:
        player_sub(g_esi,WV_ACTIVATEAPP);
        wv_forward(frame,0x45a627);
        return;
    case WV_KEYDOWN: wv_key_down(frame); return;
    case WV_SYSKEYDOWN:
    case WV_SYSKEYUP:
    case WV_SYSCOMMAND: wv_command(frame,g_esi); return;
    case WV_TIMER: wv_timer(frame); return;
    case WV_MOUSEMOVE: wv_motion(frame); return;
    case WV_USER:
        player_sub(g_esi,WV_USER);
        WV_NOARGS(frame,0x45a907,FC_ENTRY(fc_guest_drainmovieevents));
        wv_consumed(frame);
        return;
    }
    if (g_esi<WV_PAINT) {
        wv_window_message(frame);
        return;
    }
    if (g_esi<WV_KEYDOWN) player_sub(g_esi,WV_ACTIVATEAPP);
    else if (g_esi<WV_SYSCOMMAND) {
        /* DEC preserves the carry from subtracting SYSKEYDOWN. */
        player_flags(FK_DEC,g_esi-WV_SYSKEYDOWN,1,g_esi<WV_SYSKEYDOWN);
    } else if (g_esi<WV_MOUSEMOVE) player_sub(g_esi,WV_TIMER);
    else if (g_esi>WV_USER) player_sub(g_esi,WV_USER);
    else {
        wv_mouse_message(frame);
        return;
    }
    wv_forward(frame,0x45a923);
}

void fc_guest_resume_windowproc_0(void)  { wv_destroy(g_esp); }
void fc_guest_resume_windowproc_1(void)  { wv_client_change(g_esp,0); }
void fc_guest_resume_windowproc_2(void)  { wv_client_change(g_esp,1); }
void fc_guest_resume_windowproc_3(void)  { wv_activate(g_esp); }
void fc_guest_resume_windowproc_4(void)  { wv_focus(g_esp,1); }
void fc_guest_resume_windowproc_5(void)  { wv_focus(g_esp,0); }
void fc_guest_resume_windowproc_6(void)  { wv_button(g_esp,0x45a838,1,1); }
void fc_guest_resume_windowproc_7(void)  { wv_left_movie(g_esp); }
void fc_guest_resume_windowproc_8(void)  { wv_button(g_esp,0x45a888,1,0); }
void fc_guest_resume_windowproc_9(void)  { wv_button(g_esp,0x45a8a4,4,1); }
void fc_guest_resume_windowproc_10(void) { wv_button(g_esp,0x45a8c0,4,0); }
void fc_guest_resume_windowproc_11(void) { wv_button(g_esp,0x45a8dc,2,1); }
void fc_guest_resume_windowproc_12(void) { wv_button(g_esp,0x45a8f8,2,0); }
void fc_guest_resume_windowproc_13(void) { wv_forward(g_esp,0x45a923); }

static void wv_show_bitmap(uint32_t frame) {
    if ((int32_t)g_eax>0) {
        wv_lookup(frame,g_eax,0x45a995,0x45a99b);
    } else {
        WV_CALL(frame,0x45a9ac,FC_ENTRY(fc_guest_datapath),1,WV_SPLASH_FILE);
        WV_CALL(frame,0x45a9b5,FC_ENTRY(fc_guest_bitmapload),g_eax);
        wv_put(WV_SURFACE,g_eax);
        player_test(g_eax);
        if (!g_eax) return;
    }
    WV_CALL(frame,0x45a9d1,FC_ENTRY(fc_guest_blitimage),g_eax,0,0,0,0,0);
}
static void wv_poll(uint32_t frame,int repeat) {
    WV_NOARGS(frame,repeat?0x45aa44:0x45aa0f,FC_ENTRY(fc_guest_pumpmessages));
    wv_compare_byte(g_eax,1);
    if ((uint8_t)g_eax==1)
        WV_CALL(frame,repeat?0x45aa4f:0x45aa1a,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);
}
void fc_guest_splashwait(void) {
    const uint32_t frame=g_esp-4;
    g_eax=wv_low(g_eax,MEM8(frame+16));
    MEM32(frame)=g_ebx;
    g_esp=frame;
    g_ebx=wv_low(g_ebx,wv_byte(WV_MENU));
    wv_store_byte(WV_SKIP,g_eax);
    g_eax=MEM32(frame+8);
    wv_store_byte(WV_MENU,0);
    player_test(g_eax);
    wv_put(WV_DISPLAY,g_eax);
    wv_show_bitmap(frame);

    g_eax=wv_word(WV_TIMER_ID);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=wv_word(WV_WINDOW);
        WV_SLOT(frame,0x45a9ea,WV_KILL_TIMER,g_ecx,g_eax);
    }
    g_eax=MEM32(frame+12);
    player_test(g_eax);
    if (g_eax) {
        g_edx=wv_word(WV_WINDOW);
        WV_SLOT(frame,0x45aa04,WV_SET_TIMER,g_edx,1,g_eax,0);
        wv_put(WV_TIMER_ID,g_eax);
    }
    /* Activation happens between the first pump and the signed loop.
       WM_TIMER and user dismissal can both update the display word. */
    wv_poll(frame,0);
    g_eax=wv_word(WV_WINDOW);
    WV_SLOT(frame,0x45aa28,WV_SET_ACTIVE,g_eax);
    g_ecx=wv_word(WV_WINDOW);
    WV_SLOT(frame,0x45aa35,WV_FOREGROUND,g_ecx);
    g_eax=wv_word(WV_DISPLAY);
    /* Only the opening bitmap gets the new shortcut. The first pump
       drains inputs from launch before we accept a fresh press. */
    int opening=!g_eax && !MEM32(frame+8) && fc_opening_begin();
    player_test(g_eax);
    while (fc_splash_showing(g_eax)) {
        wv_poll(frame,1);
        g_eax=wv_word(WV_DISPLAY);
        if (opening && fc_splash_showing(g_eax) && fc_opening_pressed()) {
            uint32_t timer=wv_word(WV_TIMER_ID);
            if (timer) WV_SLOT(frame,0x45a9ea,WV_KILL_TIMER,wv_word(WV_WINDOW),timer);
            wv_put(WV_TIMER_ID,0);
            wv_put(WV_DISPLAY,UINT32_MAX);
            g_eax=UINT32_MAX;
        }
        player_test(g_eax);
        if (fc_splash_showing(g_eax)) fc_wait_frontend();
    }
    if (opening) fc_opening_end();
    wv_store_byte(WV_MENU,g_ebx);
    g_ebx=MEM32(frame);
    g_esp=frame+8;
}

void fc_guest_requestexit(void) {
    const uint32_t requested=MEM32(g_esp+4);
#ifdef FC_DESKTOP_PLAYER
    const uint32_t code=fc_session_request_exit(requested);
    if (code!=requested) MEM32(g_esp+4)=code;
#else
    const uint32_t code=requested;
#endif
    g_eax=code;
    wv_store_byte(WV_MENU,0);
    g_esp-=4;
    MEM32(g_esp)=g_eax;
    wv_put(WV_CLOSING,1);
    wv_call(g_esp,0x45aa86,FC_ENTRY(fc_guest_processexit),NULL,0,1);
    g_esp+=4;
}

/* Re-read the session pointer across callbacks and writes, including the
   saved field at +98. Keep the four random draws in their original order. */
void fc_guest_initdefaults(void) {
    const uint32_t frame=g_esp-8;
    g_eax=wv_word(WV_SESSION);
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_esp=frame;
    g_edi=0;
    player_test(0);
    wv_put(g_eax,3);
    g_ecx=wv_word(WV_SESSION);
    g_esi=24;
    wv_put(g_ecx+4,0);
    g_edx=wv_word(WV_SESSION);
    wv_put(g_edx+8,0);
    g_eax=wv_word(WV_SESSION);
    g_ecx=wv_word(g_eax+8);
    wv_put(g_eax+0x98,g_ecx);
    g_edx=wv_word(WV_SESSION);
    wv_put(g_edx+16,4);
    do {
        WV_NOARGS(frame,0x45b001,FC_ENTRY(fc_guest_threadrand));
        g_edx=wv_profile_draw(g_eax);
        g_ecx=1000;
        g_esi+=4;
        g_eax=wv_word(WV_SESSION);
        player_sub(g_esi,36);
        wv_put(g_eax+g_esi-4,g_edx);
    } while ((int32_t)g_esi<=36);

    const uint32_t settings[]={0,16,32,0,16,32,0,0,0,0,0,WV_DEFAULT_NAME,0};
    for (uint32_t i=0;i<sizeof settings/sizeof *settings;i++)
        wv_put(wv_word(WV_SESSION)+40+4*i,settings[i]);
    wv_put(wv_word(WV_SESSION)+0x8c,0);
    g_ecx=wv_word(WV_SESSION);
    wv_put(g_ecx+0x90,0);
    wv_put(wv_word(WV_SESSION)+0x94,0);
    g_eax=wv_word(WV_SESSION);
    wv_put(g_eax+0x5c,0);
    wv_put(wv_word(WV_SESSION)+0x60,0);
    g_edx=wv_word(WV_SESSION);
    wv_put(g_edx+0x14,0);
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_esp=frame+12;
}

static void wv_finish(uint32_t frame) {
    WV_CALL(frame,0x405a52,FC_ENTRY(fc_guest_leavesession),1);
    wv_com_tail();
}
void fc_guest_olefinish(void) {
    wv_finish(g_esp);
}
static void wv_close_display(uint32_t frame) {
    g_eax=wv_low(g_eax,wv_byte(WV_BACKEND));
    wv_test_al();
    if (!(uint8_t)g_eax) {
        g_eax=wv_low(g_eax,wv_byte(WV_DRIVER));
        wv_test_al();
        if (!(uint8_t)g_eax) return;
    }
    WV_NOARGS(frame,0x45b117,FC_ENTRY(fc_guest_displaypause));
    g_eax=wv_low(g_eax,wv_byte(WV_BACKEND));
    wv_test_al();
    /* The preview's driver cut lands on the secondary byte check even
       when the primary byte was nonzero after display release. */
    g_eax=wv_low(g_eax,wv_byte(WV_DRIVER));
    wv_test_al();
}
static void wv_free_buffer(uint32_t frame,uint32_t address,uint32_t site) {
    g_eax=wv_word(address);
    player_test(g_eax);
    if (g_eax) WV_CALL(frame,site,FC_ENTRY(fc_guest_heaprelease),g_eax);
}
void fc_guest_appcleanup(void) {
    uint32_t frame=g_esp;
    g_eax=wv_word(WV_CLOSING);
    wv_store_byte(WV_MENU,0);
    player_test(g_eax);
    if (g_eax) WV_NOARGS(frame,0x45b100,FC_ENTRY(fc_guest_recoveryclear));
    wv_close_display(frame);
    WV_NOARGS(frame,0x45b13a,FC_ENTRY(fc_guest_menurelease));
    WV_NOARGS(frame,0x45b13f,FC_ENTRY(fc_guest_prefssave));
    WV_NOARGS(frame,0x45b144,FC_ENTRY(fc_guest_bindingssave));
    WV_NOARGS(frame,0x45b149,FC_ENTRY(fc_guest_audioclose));
    wv_free_buffer(frame,WV_SESSION,0x45b158);
    wv_free_buffer(frame,WV_USER_BUFFER,0x45b16a);
    wv_free_buffer(frame,WV_FIRST_BUFFER,0x45b17c);
    wv_free_buffer(frame,WV_SECOND_BUFFER,0x45b18e);
    WV_NOARGS(frame,0x45b196,FC_ENTRY(fc_guest_arenarelease));
    WV_NOARGS(frame,0x45b19b,FC_ENTRY(fc_guest_displayclose));
    WV_NOARGS(frame,0x45b1a0,FC_ENTRY(fc_guest_movieshutdown));
    WV_NOARGS(frame,0x45b1a5,FC_ENTRY(fc_guest_installend));
    WV_NOARGS(frame,0x45b1aa,FC_ENTRY(fc_guest_readerstop));
    wv_finish(frame);
}
