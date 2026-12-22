/* Guest CRT exception handling. Keep the existing Windows HLE services
   in charge of all exception policy. No native unwinding or host signal
   handlers are installed or invoked here. */
#include "rewrite_sehsvc_frame.h"
#include "core/abi/rewrite_transfer.h"

enum {
    SH_ACTIONS=0x50, SH_CONTEXT=0x54, SH_REASON=0x58,
    SH_FIRST_FLOAT=0x497ab8, SH_FLOAT_COUNT=0x497abc, SH_ACTION_COUNT=0x497ac4,
    SH_DESTINATION=0x4953f4, SH_PARAMETER=0x4953f8, SH_PARENT_BP=0x4953fc,
    SH_UNHANDLED=0x514534, SH_UNWIND=0x514570
};

void fc_guest_signallookup(void) {
    g_edx=MEM32(g_esp+4);
    fc_frame_push(g_esi);
    g_esi=MEM32(g_esp+12);
    fc_frame_push(g_edi);
    g_edi=sh_word(SH_ACTION_COUNT);
    /* Even an empty table reads its first code. When the search finds
       a candidate the CRT checks both its address and its code again. */
    uint32_t first=sh_word(g_esi);
    g_eax=g_esi;
    g_ecx=sehsvc_slot(g_esi,g_edi);
    if (first!=g_edx) {
        do {
            g_eax+=12;
        } while (g_eax<g_ecx && sh_word(g_eax)!=g_edx);
    }
    if (g_eax<g_ecx && sh_word(g_eax)==g_edx) {
        player_sub(g_edx,g_edx);
    } else {
        g_eax=0;
        player_test(0);
    }
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_esp+=4;
}

/* Each thread has an action table. The exception filter removes all
   float handlers before invoking a single callback, reloading the range
   and table between stores. Preserve the old reason across that call. */
static void sh_float_signal(void) {
    g_ecx=sh_word(SH_FIRST_FLOAT);
    g_ebx=sh_word(SH_FLOAT_COUNT)+g_ecx;
    if (sehsvc_before(g_ecx,g_ebx)) {
        g_edx=sehsvc_slot(0,g_ecx);
        do {
            g_ebx=sh_word(g_esi+SH_ACTIONS);
            ++g_ecx;
            sh_put(g_ebx+g_edx+8,0);
            g_ebx=sh_word(SH_FIRST_FLOAT);
            g_ebp=sh_word(SH_FLOAT_COUNT);
            g_edx+=12;
            g_ebp+=g_ebx;
        } while (sehsvc_before(g_ecx,g_ebp));
        g_edx=MEM32(g_esp+24);
    }
    g_eax=sh_word(g_eax);
    g_edi=sh_word(g_esi+SH_REASON);
    SehSignalRoute route=sehsvc_float_route(g_eax);
    player_sub(g_eax,route.reason?g_eax:0xc0000092u);
    if (route.reason) sh_put(g_esi+SH_REASON,route.reason);
    g_eax=sh_word(g_esi+SH_REASON);
    fc_frame_push(g_eax);
    fc_frame_push(8);
    sh_method(route.site,g_edx,1);
    g_ecx=MEM32(g_esp+24);
    fc_frame_drop_bytes(8);
    sh_put(g_esi+SH_REASON,g_edi);
}
static void sh_signal_callback(void) {
    g_ecx=sh_word(g_esi+SH_CONTEXT);
    MEM32(g_esp+16)=g_ecx;
    g_ecx=MEM32(g_esp+28);
    sh_put(g_esi+SH_CONTEXT,g_ecx);
    g_ecx=sh_word(g_eax+4);
    player_sub(g_ecx,8);
    if (g_ecx==8) {
        sh_float_signal();
    } else {
        fc_frame_push(g_ecx);
        sh_put(g_eax+8,0);
        sh_method(0x47d1e7,g_edx,1);
        g_ecx=MEM32(g_esp+20);
        fc_frame_drop_bytes(4);
    }
    sh_put(g_esi+SH_CONTEXT,g_ecx);
    g_eax=UINT32_MAX;
    player_test(g_eax);
}
void fc_guest_signalfilter(void) {
    fc_frame_push(g_ecx);
    fc_frame_push(g_ebx);
    fc_frame_push(g_ebp);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    sh_call(0x47d005,FC_ENTRY(fc_guest_threadstate));
    g_ecx=MEM32(g_esp+24);
    g_esi=g_eax;
    g_eax=sh_word(g_esi+SH_ACTIONS);
    fc_frame_push(g_eax);
    fc_frame_push(g_ecx);
    sh_call(0x47d015,FC_ENTRY(fc_guest_signallookup));
    g_edi=0;
    g_esp+=8;
    player_sub(g_eax,0);
    if (g_eax) {
        g_edx=sh_word(g_eax+8);
        player_sub(g_edx,0);
        /* Replace the incoming fault code with the selected action. */
        MEM32(g_esp+24)=g_edx;
    }
    if (!g_eax || !g_edx) {
        g_edx=MEM32(g_esp+28);
        fc_frame_push(g_edx);
        sh_method(0x47d201,SH_UNHANDLED,0);
    } else if (g_edx==5) {
        player_sub(g_edx,5);
        sh_put(g_eax+8,0);
        g_eax=1;
    } else if (g_edx==1) {
        g_eax=UINT32_MAX;
        player_test(g_eax);
    } else {
        sh_signal_callback();
    }
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_ebp=fc_frame_pop();
    g_ebx=fc_frame_pop();
    g_ecx=fc_frame_pop();
    g_esp+=4;
}

void fc_guest_unwindtail(void) {
    sh_service_tail(SH_UNWIND);
}

/* Both routines save the same register quartet and use the restored
   frame pointer to locate the return slot. */
static void sh_leave(void) {
    g_ebp=fc_frame_pop();
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_ebx=fc_frame_pop();
    g_esp=g_ebp;
    g_ebp=fc_frame_pop();
    g_esp+=4;
}

void fc_guest_globalunwind(void) {
    fc_frame_push(g_ebp);
    g_ebp=g_esp;
    fc_frame_push(g_ebx);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    fc_frame_push(g_ebp);
    fc_frame_push(0);
    fc_frame_push(0);
    fc_frame_push(0x478a08);
    fc_frame_push(MEM32(g_ebp+8));
    sh_call(0x478a03,FC_ENTRY(fc_guest_unwindtail));
    FC_SEHSVC_RESUME(0x478a08);
    sh_leave();
}
void fc_guest_resume_globalunwind_0(void) { sh_leave(); }

void fc_guest_collisionunwind(void) {
    g_ecx=MEM32(g_esp+4);
    uint32_t flags=sh_word(g_ecx+4);
    player_flags(FK_TEST,flags,6,0);
    g_eax=1;
    if (sehsvc_unwinding(flags)) {
        g_eax=MEM32(g_esp+8);
        g_edx=MEM32(g_esp+16);
        sh_put(g_edx,g_eax);
        g_eax=3;
    }
    g_esp+=4;
}

void fc_guest_recordtransfer(void) {
    fc_frame_push(g_ebx);
    fc_frame_push(g_ecx);
    /* EBP belongs to the enclosing registration, not this helper.
       Its first argument is copied for the CRT transfer record. */
    g_ecx=sh_word(g_ebp+8);
    sh_put(SH_PARAMETER,g_ecx);
    sh_put(SH_DESTINATION,g_eax);
    sh_put(SH_PARENT_BP,g_ebp);
    g_ecx=fc_frame_pop();
    g_ebx=fc_frame_pop();
    g_esp+=8;
}

void fc_guest_scopeunwind(void) {
    fc_frame_push(g_ebx);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    g_eax=MEM32(g_esp+16);
    fc_frame_push(g_eax);
    fc_frame_push(0xfffffffeu);
    fc_frame_push(0x478a10);
    fc_frame_push(sh_word(FS_BASE));
    sh_put(FS_BASE,g_esp);

    /* Each finalizer can change the next active level. Publish its
       enclosing level first, then reload the registration at the top
       of the loop. Scopes with filters have no finalizer here. */
    for (;;) {
        g_eax=MEM32(g_esp+32);
        g_ebx=sh_word(g_eax+8);
        g_esi=sh_word(g_eax+12);
        if (g_esi==UINT32_MAX || g_esi==MEM32(g_esp+36)) break;
        g_esi*=3;
        g_ecx=sh_word(g_ebx+4*g_esi);
        MEM32(g_esp+8)=g_ecx;
        sh_put(g_eax+12,g_ecx);
        uint32_t filter=sh_word(g_ebx+4*g_esi+4);
        player_sub(filter,0);
        if (!filter) {
            fc_frame_push(0x101);
            g_eax=sh_word(g_ebx+4*g_esi+8);
            sh_call(0x478a81,FC_ENTRY(fc_guest_recordtransfer));
            sh_method(0x478a86,g_ebx+4*g_esi+8,0);
        }
    }
    sh_put(FS_BASE,fc_frame_pop());
    fc_frame_drop_bytes(12);
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_ebx=fc_frame_pop();
    g_esp+=4;
}

static void sh_finish_scope(void) {
    FC_SEHSVC_RESUME(0x478b9d);
    sh_leave();
}
static void sh_selected_handler(void) {
    g_edi=sh_word(g_ebx+8);
    fc_frame_push(g_ebx);
    sh_call(0x478b42,FC_ENTRY(fc_guest_globalunwind));
    fc_frame_drop_bytes(4);

    g_ebp=g_ebx+16;
    fc_frame_push(g_esi);
    fc_frame_push(g_ebx);
    sh_call(0x478b4f,FC_ENTRY(fc_guest_scopeunwind));
    fc_frame_drop_bytes(8);

    g_ecx=3*g_esi;
    fc_frame_push(1);
    g_eax=sh_word(g_edi+4*g_ecx+8);
    sh_call(0x478b60,FC_ENTRY(fc_guest_recordtransfer));
    g_eax=sh_word(g_edi+4*g_ecx);
    sh_put(g_ebx+12,g_eax);
    sh_method(0x478b6b,g_edi+4*g_ecx+8,0);
}
/* A negative filter resumes execution, zero examines the enclosing
   scope, and positive selects this handler. Preserve the PC continuation
   when a callback returns rather than transferring out of this frame. */
static void sh_search(void) {
    for (;;) {
        FC_SEHSVC_RESUME(0x478b1b);
        player_sub(g_esi,UINT32_MAX);
        if (g_esi==UINT32_MAX) {
            g_eax=1;
            break;
        }
        g_ecx=3*g_esi;
        uint32_t filter=sh_word(g_edi+4*g_ecx+4);
        player_sub(filter,0);
        if (filter) {
            fc_frame_push(g_esi);
            fc_frame_push(g_ebp);
            g_ebp=g_ebx+16;
            sh_method(0x478b2f,g_edi+4*g_ecx+4,0);
            g_ebp=fc_frame_pop();
            g_esi=fc_frame_pop();
            g_ebx=MEM32(g_ebp+12);
            player_test(g_eax);
            int choice=sehsvc_filter_result(g_eax);
            if (choice<0) {
                g_eax=0;
                break;
            }
            if (choice>0) sh_selected_handler();
        }
        g_edi=sh_word(g_ebx+8);
        g_ecx=3*g_esi;
        g_esi=sh_word(g_edi+4*g_ecx);
    }
    sh_finish_scope();
}
void fc_guest_scopehandler(void) {
    fc_frame_push(g_ebp);
    g_ebp=g_esp;
    g_esp-=8;
    fc_frame_push(g_ebx);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    fc_frame_push(g_ebp);
    g_ebx=MEM32(g_ebp+12);
    g_eax=MEM32(g_ebp+8);
    uint32_t flags=sh_word(g_eax+4);
    player_flags(FK_TEST,flags,6,0);
    if (sehsvc_unwinding(flags)) {
        fc_frame_push(g_ebp);
        g_ebp=g_ebx+16;
        fc_frame_push(UINT32_MAX);
        fc_frame_push(g_ebx);
        sh_call(0x478b8f,FC_ENTRY(fc_guest_scopeunwind));
        fc_frame_drop_bytes(8);
        g_ebp=fc_frame_pop();
        g_eax=1;
        sh_finish_scope();
        return;
    }
    MEM32(g_ebp-8)=g_eax;
    g_eax=MEM32(g_ebp+16);
    MEM32(g_ebp-4)=g_eax;
    g_eax=g_ebp-8;
    sh_put(g_ebx-4,g_eax);
    g_esi=sh_word(g_ebx+12);
    g_edi=sh_word(g_ebx+8);
    sh_search();
}
void fc_guest_resume_scopehandler_0(void) { sh_search(); }
void fc_guest_resume_scopehandler_1(void) { sh_leave(); }
