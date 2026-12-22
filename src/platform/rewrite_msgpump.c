/* Run the local Windows queue until PeekMessage reports no work or sends
   WM_QUIT. The three service addresses live across calls. A dispatch can
   re-enter the guest through the active window procedure. */
#include "core/play_session.h"
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_msgpump.h"
#include <stdio.h>

enum { PEEK=0x5146b8, TRANSLATE=0x5146bc, DISPATCH=0x5146c0, QUIT_MESSAGE=18 };

static uint32_t pump_import(uint32_t slot) {
    uint32_t value=MEM32(slot);
    return value;
}

static void pump_push(uint32_t value) {
    g_esp-=4;
    MEM32(g_esp)=value;
}

static uint32_t pump_pop(void) {
    uint32_t value=MEM32(g_esp);
    g_esp+=4;
    return value;
}

static void pump_service(uint32_t site,uint32_t target) {
    (void)site;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) {
        uint32_t parent=g_cur_func;
        pump_push(RECOMP_RETADDR);
        child();
        g_cur_func=parent;
    } else {
        if (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))
            fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
        g_eax=0;
    }
}

static int pump_next(uint32_t site) {
    g_eax=g_esp+16;
    pump_push(1); /* remove */
    pump_push(0);
    pump_push(0);
    pump_push(0);
    pump_push(g_eax);
    pump_service(site,g_esi);
    player_test(g_eax);
    return g_eax!=0;
}

void fc_guest_pumpmessages(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_pump();
#endif
    player_sub(g_esp,28);
    g_esp-=28;
    pump_push(g_ebx);
    pump_push(g_ebp);
    pump_push(g_esi);
    g_esi=pump_import(PEEK);
    pump_push(g_edi);
    unsigned quit=0;
    if (pump_next(0x414aea)) {
        g_edi=pump_import(TRANSLATE);
        g_ebx=pump_import(DISPATCH);
        g_ebp=QUIT_MESSAGE;
        do {
            uint32_t message=MEM32(g_esp+20);
            player_sub(message,g_ebp);
            if (message==g_ebp) {
                quit=1;
                break;
            }
            g_ecx=g_esp+16;
            pump_push(g_ecx);
            pump_service(0x414b0c,g_edi);
            g_edx=g_esp+16;
            pump_push(g_edx);
            pump_service(0x414b13,g_ebx);
        } while (pump_next(0x414b22));
    }
    g_eax=(g_eax&0xffffff00u)|quit;
    g_edi=pump_pop();
    g_esi=pump_pop();
    g_ebp=pump_pop();
    g_ebx=pump_pop();
    player_add(g_esp,28);
    g_esp+=28+4;
}
