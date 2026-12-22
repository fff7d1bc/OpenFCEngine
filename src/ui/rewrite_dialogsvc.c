/* Windows dialog boundaries. The frontend keeps the resource and
   callback check, handles local-only notices and owns the real UI. The
   only guest callback here is the original modal pause procedure. */
#include "rewrite_dialogsvc_frame.h"

enum {
    DG_INSTANCE=0x4a005c, DG_WINDOW=0x4a0054, DG_PREFERENCE=0x4995f8, DG_ACTIVE=0x511fb8,
    DG_PROFILE=0x498d00, DG_LOADING=0x498d10, DG_COMPLETE=0x499628, DG_ABORT=0x49960c,
    DG_CREATE=0x499618, DG_READINESS=0x499624, DG_LEVELS=0x511e25,
    DG_PAUSE_ITEMS=0x4861b0,
    DG_LAUNCH=0x514654, DG_BOX=0x51464c, DG_TITLE=0x51466c, DG_ITEM_TEXT=0x514634,
    DG_ITEM=0x514648, DG_FOCUS=0x514664, DG_END=0x514668, DG_POSITION=0x514670,
    DG_RECT=0x514674
};

/* Pass the legacy callback address as data to the existing dialog shim.
   The shim decides whether to route the request to a guest callback. */
static inline void dg_request(uint32_t site,uint32_t instance,uint32_t window,
                              uint32_t resource,uint32_t callback) {
    dg_push(0);
    dg_push(callback);
    dg_push(window);
    dg_push(resource);
    dg_push(instance);
    dg_service(site,DG_LAUNCH);
}

void fc_guest_dialogprefs(void) {
    g_eax=dg_word(DG_WINDOW);
    g_ecx=dg_word(DG_INSTANCE);
    dg_request(0x402016,g_ecx,g_eax,101,0x402030);
    g_edx=dg_word(DG_PREFERENCE);
    dg_put(DG_ACTIVE,g_edx);
    g_esp+=4;
}

static void dg_labels(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+12);
    dg_push(g_ebx);
    dg_push(g_ebp);
    g_ebp=MEM32(sp+4);
    dg_push(g_esi);
    dg_push(g_edi);
    if (g_eax) {
        player_test(g_eax);
        dg_push(g_eax);
        dg_push(g_ebp);
        dg_service(0x402872,DG_TITLE);
    }
    g_edi=MEM32(sp+20);
    player_test(g_edi);
    if ((int32_t)g_edi>0) {
        g_esi=MEM32(sp+16);
        g_ebx=dg_word(DG_ITEM_TEXT);
        do {
            g_eax=dg_word(g_esi+4);
            g_ecx=dg_word(g_esi);
            dg_push(g_eax);
            dg_push(g_ecx);
            dg_push(g_ebp);
            dg_cached(0x402892,g_ebx);
            g_esi+=8;
            player_flags(FK_DEC,g_edi,1,g_esi<8);
            --g_edi;
        } while (g_edi);
    }
    g_edi=dg_pop();
    g_esi=dg_pop();
    g_ebp=dg_pop();
    g_ebx=dg_pop();
    g_esp+=4;
}
void fc_guest_dialoglabels(void) { dg_labels(); }
/* The dispatch catalog also exposes the final 96 bytes of a byte selector
   array as code. No supported UI call starts there. The first 47 identical
   byte adds and final byte read have only an interior flags handoff. */
void fc_guest_dialogselector(void) {
    uint32_t sum=(uint8_t)(g_eax+47*4);
    uint32_t extra=dg_byte(g_ebx);
    player_flags(FK_NARROW(FK_ADD,24),sum<<24,extra<<24,sum+extra>255);
    g_eax=dialogsvc_low(g_eax,sum+extra);
    FC_DIALOGSVC_RESUME(0x402860);
    dg_labels();
}

void fc_guest_dialogcenter(void) {
    const uint32_t sp=g_esp,rect=sp-16;
    dg_reserve(28);
    g_eax=rect;
    dg_push(g_esi);
    g_esi=MEM32(sp+4);
    dg_push(g_edi);
    dg_push(rect);
    dg_push(g_esi);
    dg_service(0x4028af,DG_RECT);

    /* The fourth output overwrites the original window argument. If the
       display is inactive these four guest words retain their old values. */
    g_eax=sp-28;
    g_edx=sp-24;
    g_ecx=sp-20;
    dg_push(sp+4);
    dg_push(g_edx);
    dg_push(g_eax);
    dg_push(g_ecx);
    dg_call(0x4028c9,FC_ENTRY(fc_guest_clientbounds));
    g_esp+=16;

    uint32_t height=MEM32(rect+12)-MEM32(rect+4);
    uint32_t top=MEM32(sp-28);
    uint32_t y=top+dialogsvc_offset(top,MEM32(sp+4),height);
    dg_push(1);
    dg_push(0);
    dg_push(0);
    dg_push(y);
    uint32_t width=MEM32(rect+8)-MEM32(rect);
    g_ecx=MEM32(sp-20);
    g_edx=0u-(width>>31);
    g_eax=dialogsvc_half(width);
    uint32_t offset=dialogsvc_offset(g_ecx,MEM32(sp-24),width);
    player_add(offset,g_ecx);
    g_edi=offset+g_ecx;
    dg_push(g_edi);
    dg_push(0);
    dg_push(g_esi);
    dg_service(0x402924,DG_POSITION);
    g_edi=dg_pop();
    g_esi=dg_pop();
    dg_drop(28);
    g_esp+=4;
}

void fc_guest_dialogready(void) {
    dg_call(0x4039e0,FC_ENTRY(fc_guest_sessionbit));
    uint32_t marked=dg_byte(DG_READINESS);
    dg_test8(marked,g_eax);
    g_eax=dialogsvc_low(g_eax,(marked&g_eax)!=0);
    g_esp+=4;
}

/* Both operations share the original profile chooser. It may change
   the main window, and the message service can change the completion
   byte once more before the caller reads the final result. */
static void dg_profile(int loading) {
    g_ecx=dg_word(DG_WINDOW);
    g_edx=dg_word(DG_INSTANCE);
    g_eax=MEM32(g_esp+4);
    dg_put_byte(DG_LOADING,loading);
    dg_put(DG_PROFILE,g_eax);
    dg_request(loading?0x40407a:0x403a1a,g_edx,g_ecx,163,0x403a50);
    g_eax=dialogsvc_low(g_eax,dg_byte(DG_COMPLETE));
    dg_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        g_eax=dg_word(DG_WINDOW);
        dg_push(64);
        dg_push(loading?0x4867c0:0x4867b4);
        dg_push(loading?0x486810:0x486798);
        dg_push(g_eax);
        dg_service(loading?0x40409b:0x403a3b,DG_BOX);
    }
    g_eax=dialogsvc_low(g_eax,dg_byte(DG_COMPLETE));
    g_esp+=4;
}
void fc_guest_dialogsave(void) { dg_profile(0); }
void fc_guest_dialogload(void) { dg_profile(1); }
void fc_guest_dialogpause(void) {
    g_eax=dg_word(DG_WINDOW);
    g_ecx=dg_word(DG_INSTANCE);
    dg_request(0x4040c9,g_ecx,g_eax,166,0x4040e0);
    g_eax=dialogsvc_low(g_eax,dg_byte(DG_ABORT));
    g_esp+=4;
}

static void dg_return(void) {
    g_eax=0;
    player_test(0);
    g_esi=dg_pop();
    g_esp+=20;
}
static void dg_finish_pause(unsigned quit) {
    uint32_t window=MEM32(g_esp+8);
    if (quit) g_eax=window;
    else g_ecx=window;
    dg_push(0);
    dg_push(window);
    dg_put_byte(DG_ABORT,quit);
    dg_service(quit?0x404125:0x40413f,DG_END);
    dg_return();
}
static void dg_focus(void) {
    g_ecx=MEM32(g_esp+8);
    dg_push(g_esi);
    dg_push(g_ecx);
    dg_service(0x4041c0,DG_ITEM);
    dg_push(g_eax);
    dg_service(0x4041c7,DG_FOCUS);
    dg_return();
}
static void dg_pause_settings(int audio) {
    g_edx=dg_word(DG_WINDOW);
    g_eax=dg_word(DG_INSTANCE);
    if (audio) {
        dg_request(0x404164,g_eax,g_edx,152,0x402930);
        /* Load the three bytes separately in effects, music, speech
           order. Each earlier setter can change the next live value. */
        player_test(0);
        g_ecx=dg_byte(DG_LEVELS);
        dg_push(g_ecx);
        dg_call(0x404173,FC_ENTRY(fc_guest_effectslevel));
        dg_drop(4);
        g_edx=dg_byte(DG_LEVELS+1);
        dg_push(g_edx);
        dg_call(0x404184,FC_ENTRY(fc_guest_musicmaster));
        dg_drop(4);
        g_eax=dg_byte(DG_LEVELS+2);
        dg_push(g_eax);
        dg_call(0x404194,FC_ENTRY(fc_guest_speechlevel));
        dg_drop(4);
    } else {
        dg_request(0x4041b4,g_eax,g_edx,113,0x402bb0);
    }
    FC_DIALOGSVC_RESUME(0x4041ba);
    dg_focus();
}
static void dg_initialize_pause(void) {
    g_esi=MEM32(g_esp+8);
    dg_push(g_esi);
    dg_call(0x4041d8,FC_ENTRY(fc_guest_dialogcenter));
    dg_drop(4);
    dg_push(4);
    dg_push(DG_PAUSE_ITEMS);
    dg_push(0);
    dg_push(166);
    dg_push(g_esi);
    dg_call(0x4041ef,FC_ENTRY(fc_guest_dialoglabels));
    g_esp+=20;
}

void fc_guest_pauseproc(void) {
    uint32_t message=MEM32(g_esp+8);
    dg_push(g_esi);
    if (message==0x110) {
        player_sub(message,0x110);
        g_eax=0;
        dg_initialize_pause();
    } else if (message==0x111) {
        uint32_t command=MEM32(g_esp+16);
        g_esi=command&65535u;
        g_eax=dialogsvc_command(command);
        if (g_eax<4) {
            player_sub(g_eax,3);
            enum { PAUSE_QUIT, PAUSE_RESUME, PAUSE_AUDIO, PAUSE_CONTROLS };
            switch (g_eax) {
            case PAUSE_QUIT:     FC_DIALOGSVC_RESUME(0x404117); dg_finish_pause(1); return;
            case PAUSE_RESUME:   FC_DIALOGSVC_RESUME(0x404131); dg_finish_pause(0); return;
            case PAUSE_AUDIO:    FC_DIALOGSVC_RESUME(0x40414b); dg_pause_settings(1); return;
            case PAUSE_CONTROLS: FC_DIALOGSVC_RESUME(0x40419e); dg_pause_settings(0); return;
            }
        }
    }
    dg_return();
}
void fc_guest_resume_pauseproc_0(void) { dg_finish_pause(1); }
void fc_guest_resume_pauseproc_1(void) { dg_finish_pause(0); }
void fc_guest_resume_pauseproc_2(void) { dg_pause_settings(1); }
void fc_guest_resume_pauseproc_3(void) { dg_pause_settings(0); }
void fc_guest_resume_pauseproc_4(void) { dg_focus(); }

/* The local preview reports these options through its existing notice and
   returns zero. Retain the PC success path for paired service-return tests.
   No connection or discovery service is requested here. */
static void dg_session_prompt(int host) {
    dg_put_byte(DG_CREATE,host);
    dg_call(host?0x405017:0x405057,FC_ENTRY(fc_guest_displaygdi));
    g_eax=dg_word(DG_WINDOW);
    g_ecx=dg_word(DG_INSTANCE);
    if (host) dg_request(0x405035,g_ecx,g_eax,168,0x404210);
    else dg_request(0x405075,g_ecx,g_eax,167,0x404910);
    if (g_eax) {
        player_test(g_eax);
        dg_call(host?0x40503f:0x40507f,FC_ENTRY(fc_guest_refreshmenu));
        /* The caller's return occupies menulayout's one argument slot. */
        dg_call(host?0x405044:0x405084,FC_ENTRY(fc_guest_menulayout));
        g_eax=dialogsvc_low(g_eax,1);
    } else dg_test8(0,0);
    g_esp+=4;
}
void fc_guest_dialoghost(void) { dg_session_prompt(1); }
void fc_guest_dialogjoin(void) { dg_session_prompt(0); }
