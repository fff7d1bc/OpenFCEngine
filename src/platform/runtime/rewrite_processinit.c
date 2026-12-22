/* CRT entry, CRT thread thunk and cleanup. The guest owns every
   callback, stack frame and exit. Live HLE service calls are the only
   operations that can terminate a process or discard a worker. */
#include "rewrite_processinit_frame.h"
#include "core/abi/rewrite_transfer.h"

enum {
    PI_PRECISION=0x4953d8, PI_START_HOOK=0x4953dc, PI_THREAD_SLOT=0x497a3c,
    PI_SYSTEM=0x4cd654, PI_CALLABLE=0x4cd688, PI_EXITING=0x4cd68c,
    PI_EXIT_CALLED=0x4cd690, PI_ENVIRONMENT=0x4cd69c, PI_COMMAND=0x513fe4,
    PI_EXIT_NEXT=0x513fe8, PI_EXIT_FIRST=0x513fec,
    PI_GET_PROCESS=0x5144c8, PI_GET_THREAD_ID=0x5144cc,
    PI_GET_VERSION=0x514564, PI_GET_COMMAND=0x514568, PI_GET_STARTUP=0x51456c,
    PI_SET_THREAD=0x514574, PI_TERMINATE=0x514578, PI_GET_MODULE=0x5145f4,
    PI_EXIT=0x51462c
};

/* Half-open range of guest callbacks. Null slots remain visible reads.
   The final slot determines EAX, including a trailing null. */
void fc_guest_crtcallbacks(void) {
    fc_frame_push(g_esi);
    g_esi=MEM32(g_esp+8);
    fc_frame_push(g_edi);
    g_edi=MEM32(g_esp+16);
    while (g_esi<g_edi) {
        g_eax=pi_word(g_esi);
        player_test(g_eax);
        if (g_eax) pi_callback(0x477f24);
        g_esi+=4;
    }
    player_sub(g_esi,g_edi);
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_esp+=4;
}

static void pi_callbacks(uint32_t site,uint32_t first,uint32_t limit) {
    fc_frame_push(limit);
    fc_frame_push(first);
    pi_call(site,FC_ENTRY(fc_guest_crtcallbacks));
    fc_frame_drop_bytes(8);
}

void fc_guest_crtboot(void) {
    /* The precision provider and its existing policy live inside the
       installed callback. Keep the actual guest target and stack. */
    g_eax=pi_word(PI_PRECISION);
    player_test(g_eax);
    if (g_eax) pi_callback(0x477dc9);
    pi_callbacks(0x477dd5,0x486008,0x486014);
    pi_callbacks(0x477de7,0x486000,0x486004);
    g_esp+=4;
}

static void pi_exit_request(uint32_t site,unsigned quick) {
    g_eax=MEM32(g_esp+4);
    fc_frame_push(0);
    fc_frame_push(quick);
    fc_frame_push(g_eax);
    pi_call(site,FC_ENTRY(fc_guest_exitdispatch));
    fc_frame_drop_bytes(12);
    g_esp+=4;
}
void fc_guest_processexit(void) { pi_exit_request(0x477df9,0); }
void fc_guest_quickexit(void) { pi_exit_request(0x477e19,1); }

/* Dynamic atexit entries run newest first. Each callback can move the
   lower bound. Keep the current cursor and reload only the bound. */
static void pi_reverse_exit(void) {
    g_ecx=pi_word(PI_EXIT_FIRST);
    player_test(g_ecx);
    if (!g_ecx) return;
    g_esi=pi_word(PI_EXIT_NEXT);
    for (;;) {
        g_esi-=4;
        player_sub(g_esi,g_ecx);
        if (g_esi<g_ecx) break;
        g_eax=pi_word(g_esi);
        player_test(g_eax);
        if (g_eax) {
            pi_callback(0x477e8d);
            g_ecx=pi_word(PI_EXIT_FIRST);
        }
    }
}
void fc_guest_exitdispatch(void) {
    fc_frame_push(g_ebx);
    fc_frame_push(g_ebp);
    fc_frame_push(g_esi);
    pi_call(0x477e33,FC_ENTRY(fc_guest_exitlock));
    g_eax=pi_word(PI_EXIT_CALLED);
    g_ebp=MEM32(g_esp+16);
    player_sub(g_eax,1);
    if (g_eax==1) {
        fc_frame_push(g_ebp); /* second TerminateProcess argument, already pending */
        pi_service(0x477e47,PI_GET_PROCESS);
        fc_frame_push(g_eax);
        pi_service(0x477e4e,PI_TERMINATE);
    }
    g_eax=MEM32(g_esp+20);
    g_ebx=MEM32(g_esp+24);
    player_test(g_eax);
    pi_put(PI_EXITING,1);
    pi_put_byte(PI_CALLABLE,g_ebx);
    if (!g_eax) {
        pi_reverse_exit();
        pi_callbacks(0x477ea6,0x486018,0x486020);
    }
    pi_callbacks(0x477eb8,0x486024,0x486028);
    player_test(g_ebx); /* the return decision uses the whole word */
    if (g_ebx) {
        pi_call(0x477ec4,FC_ENTRY(fc_guest_exitunlock));
    } else {
        fc_frame_push(g_ebp);
        pi_put(PI_EXIT_CALLED,1);
        pi_service(0x477ed8,PI_EXIT);
    }
    g_esi=fc_frame_pop();
    g_ebp=fc_frame_pop();
    g_ebx=fc_frame_pop();
    g_esp+=4;
}

/* Registration is at EBP-16. Save the original parent ESP after the
   three nonvolatile registers, for use by either exception handler. */
static void pi_register(uint32_t scope,uint32_t locals) {
    fc_frame_push(g_ebp);
    g_ebp=g_esp;
    fc_frame_push(UINT32_MAX);
    fc_frame_push(scope);
    fc_frame_push(0x478ae8);
    g_eax=pi_word(FS_BASE);
    fc_frame_push(g_eax);
    pi_put(FS_BASE,g_esp);
    player_add(g_esp,0u-locals);
    g_esp-=locals;
    fc_frame_push(g_ebx);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    MEM32(g_ebp-24)=g_esp;
}
static void pi_fail(uint32_t site,unsigned code) {
    fc_frame_push(code);
    pi_call(site,FC_ENTRY(fc_guest_fatalruntime));
    fc_frame_drop_bytes(4);
}

/* The installed ExitThread/ExitProcess services do not normally return.
   A direct entry or returning provider still has an exact guest tail. */
static void pi_finish(int worker) {
    FC_PROCESSINIT_RESUME(worker?0x4782ee:0x478d6e);
    fc_frame_drop_bytes(4);
    MEM32(g_ebp-4)=UINT32_MAX;
    if (worker) {
        g_eax=0;
        player_test(0);
    }
    g_ecx=MEM32(g_ebp-16);
    pi_put(FS_BASE,g_ecx);
    g_edi=fc_frame_pop();
    g_esi=fc_frame_pop();
    g_ebx=fc_frame_pop();
    g_esp=g_ebp;
    g_ebp=fc_frame_pop();
    g_esp+=worker?8:4;
}

void fc_guest_workerentry(void) {
    pi_register(0x484758,12);
    g_esi=MEM32(g_ebp+8);
    fc_frame_push(g_esi);
    g_eax=pi_word(PI_THREAD_SLOT);
    fc_frame_push(g_eax);
    pi_service(0x478290,PI_SET_THREAD);
    player_test(g_eax);
    if (!g_eax) pi_fail(0x47829c,16);
    pi_service(0x4782a4,PI_GET_THREAD_ID);
    pi_put(g_esi,g_eax);
    g_eax=pi_word(PI_START_HOOK);
    player_test(g_eax);
    if (g_eax) pi_callback(0x4782b5);
    MEM32(g_ebp-4)=0;
    g_ecx=pi_word(g_esi+76);
    fc_frame_push(g_ecx);
    pi_service(0x4782c2,g_esi+72);
    fc_frame_push(g_eax);
    pi_call(0x4782c6,FC_ENTRY(fc_guest_threadfinish));
    pi_finish(1);
}
void fc_guest_resume_workerentry_0(void) { pi_finish(1); }

static void pi_filter(int worker) {
    g_eax=MEM32(g_ebp-20);
    uint32_t record=pi_word(g_eax);
    if (worker) g_edx=record;
    else g_ecx=record;
    g_ecx=pi_word(record);
    MEM32(g_ebp-(worker?28:104))=g_ecx;
    fc_frame_push(g_eax);
    fc_frame_push(g_ecx);
    pi_call(worker?0x4782d9:0x478d59,FC_ENTRY(fc_guest_signalfilter));
    fc_frame_drop_bytes(8);
    g_esp+=4;
}
void fc_guest_workerfilter(void) { pi_filter(1); }
void fc_guest_processfilter(void) { pi_filter(0); }

void fc_guest_workerabort(void) {
    g_esp=MEM32(g_ebp-24);
    g_eax=MEM32(g_ebp-28);
    fc_frame_push(g_eax);
    pi_call(0x4782e9,FC_ENTRY(fc_guest_quickexit));
    pi_finish(1);
}
void fc_guest_processabort(void) {
    g_esp=MEM32(g_ebp-24);
    g_edx=MEM32(g_ebp-104);
    fc_frame_push(g_edx);
    pi_call(0x478d69,FC_ENTRY(fc_guest_quickexit));
    pi_finish(0);
}

static void pi_system_version(void) {
    pi_service(0x478c16,PI_GET_VERSION);
    CrtVersion version=processinit_version(g_eax);
    g_edx=version.minor;
    pi_put(PI_SYSTEM+12,g_edx);
    g_ecx=version.major;
    pi_put(PI_SYSTEM+8,g_ecx);
    g_ecx=version.pair;
    pi_put(PI_SYSTEM+4,g_ecx);
    player_shift(version.build,(g_eax>>15)&1);
    g_eax=version.build;
    pi_put(PI_SYSTEM,g_eax);
}
static void pi_advance(void) {
    player_flags(FK_INC,g_esi,1,g_flag_cf);
    MEM32(g_ebp-100)=++g_esi;
}
/* Quoted names skip the trail byte following a multibyte lead. The
   unquoted route stops at the first byte no greater than a space. */
static void pi_quoted_name(void) {
    for (;;) {
        pi_advance();
        uint32_t ch=pi_byte(g_esi);
        g_eax=processinit_byte(g_eax,ch);
        if (!ch || ch=='"') break;
        player_flags(FK_TEST,g_eax,255,0);
        g_eax=ch;
        fc_frame_push(ch);
        pi_call(0x478cdf,FC_ENTRY(fc_guest_isleadbyte));
        fc_frame_drop_bytes(4);
        player_test(g_eax);
        if (g_eax) pi_advance();
    }
    uint32_t last=pi_byte(g_esi);
    fc_frame_cmp8(last,'"');
    if (last=='"') pi_advance();
}
static void pi_plain_name(void) {
    for (;;) {
        FC_PROCESSINIT_RESUME(0x478d89);
        uint32_t ch=pi_byte(g_esi);
        fc_frame_cmp8(ch,32);
        if (ch<=32) return;
        pi_advance();
    }
}
static void pi_skip_separators(void) {
    for (;;) {
        FC_PROCESSINIT_RESUME(0x478cfa);
        uint32_t ch=pi_byte(g_esi);
        g_eax=processinit_byte(g_eax,ch);
        if (ch) fc_frame_cmp8(ch,32);
        else player_flags(FK_NARROW(FK_TEST,24),0,0,0);
        if (!processinit_separator(ch)) return;
        pi_advance();
    }
}
static void pi_run_window(void) {
    pi_skip_separators();
    /* The 68-byte startup packet lies at EBP-92. Clear dwFlags
       before the OS call, then consult only its low byte. */
    MEM32(g_ebp-48)=0;
    g_eax=g_ebp-92;
    fc_frame_push(g_eax);
    pi_service(0x478d15,PI_GET_STARTUP);
    uint32_t flags=MEM8(g_ebp-48),mode=0;
    if (flags&1) {
        mode=MEM32(g_ebp-44);
        player_flags(FK_TEST,mode,0xffff,0);
    } else {
        player_flags(FK_NARROW(FK_TEST,24),flags<<24,1u<<24,0);
    }
    g_eax=processinit_show(flags,mode);

    /* Three WinMain arguments remain live during GetModuleHandleA. */
    fc_frame_push(g_eax);
    fc_frame_push(g_esi);
    fc_frame_push(0);
    fc_frame_push(0);
    pi_service(0x478d36,PI_GET_MODULE);
    fc_frame_push(g_eax);
    pi_call(0x478d3d,FC_ENTRY(fc_guest_winmain));
    MEM32(g_ebp-96)=g_eax;
    fc_frame_push(g_eax);
    pi_call(0x478d46,FC_ENTRY(fc_guest_processexit));
    pi_finish(0);
}
void fc_guest_processentry(void) {
    pi_register(0x484768,88);
    pi_system_version();

    pi_call(0x478c47,FC_ENTRY(fc_guest_smallopen));
    player_test(g_eax);
    if (!g_eax) pi_fail(0x478c52,28);
    pi_call(0x478c5a,FC_ENTRY(fc_guest_threadboot));
    player_test(g_eax);
    if (!g_eax) pi_fail(0x478c65,16);
    MEM32(g_ebp-4)=0;
    pi_call(0x478c74,FC_ENTRY(fc_guest_fdstartup));
    pi_call(0x478c79,FC_ENTRY(fc_guest_initpage));
    pi_service(0x478c7e,PI_GET_COMMAND);
    pi_put(PI_COMMAND,g_eax);
    pi_call(0x478c89,FC_ENTRY(fc_guest_readenv));
    pi_put(PI_ENVIRONMENT,g_eax);
    player_test(g_eax);
    if (g_eax) {
        g_eax=pi_word(PI_COMMAND);
        player_test(g_eax);
    }
    if (!g_eax) {
        fc_frame_push(UINT32_MAX);
        pi_call(0x478ca2,FC_ENTRY(fc_guest_processexit));
        fc_frame_drop_bytes(4);
    }
    pi_call(0x478caa,FC_ENTRY(fc_guest_buildargv));
    pi_call(0x478caf,FC_ENTRY(fc_guest_expandenv));
    pi_call(0x478cb4,FC_ENTRY(fc_guest_crtboot));

    g_esi=pi_word(PI_COMMAND);
    MEM32(g_ebp-100)=g_esi;
    uint32_t first=pi_byte(g_esi);
    fc_frame_cmp8(first,'"');
    if (first=='"') pi_quoted_name();
    else pi_plain_name();
    pi_run_window();
}
void fc_guest_resume_processentry_0(void) { pi_run_window(); }
void fc_guest_resume_processentry_1(void) { pi_finish(0); }
void fc_guest_resume_processentry_2(void) { pi_plain_name(); pi_run_window(); }
