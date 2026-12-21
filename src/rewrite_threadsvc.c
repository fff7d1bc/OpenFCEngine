/* CRT worker setup on the original guest stack. The HLE owns thread
   creation, the TLS slots, last error, and actual termination. */
#include "rewrite_threadsvc_frame.h"

enum {
    THREAD_SLOT=0x497a3c, THREAD_EXCEPTIONS=0x497a40,
    THREAD_END_HOOK=0x4953e0, THREAD_ENTRY=0x478260,
    THREAD_CREATE=0x51458c, THREAD_EXIT=0x514598, THREAD_CURRENT_ID=0x5144cc,
    THREAD_GET_ERROR=0x5145f0, THREAD_SET_ERROR=0x51461c,
    THREAD_TLS_ALLOC=0x51453c, THREAD_TLS_GET=0x514538, THREAD_TLS_SET=0x514574
};

void fc_guest_threaddefaults(void) {
    g_eax=MEM32(g_esp+4);
    thread_put(g_eax+THREAD_EXCEPTION_LIST,THREAD_EXCEPTIONS);
    thread_put(g_eax+THREAD_RANDOM_STATE,1);
    g_esp+=4;
}

static inline void thread_allocate(uint32_t f,uint32_t site) {
    THREAD_CALL(f,site,FC_ENTRY(fc_guest_heapzero),1,THREAD_RECORD_BYTES);
    g_esi=g_eax;
    player_test(g_esi);
}
static inline void thread_identify(uint32_t f,uint32_t defaults,uint32_t identity) {
    THREAD_CALL(f,defaults,FC_ENTRY(fc_guest_threaddefaults),g_esi);
    thread_query(f,identity,THREAD_CURRENT_ID);
    thread_put(g_esi+THREAD_ID,g_eax);
    thread_put(g_esi+THREAD_HANDLE,UINT32_MAX);
}
static inline void thread_require_state(uint32_t frame,uint32_t site) {
    THREAD_CALL(frame,site,FC_ENTRY(fc_guest_fatalruntime),16);
}

void fc_guest_threadboot(void) {
    uint32_t f=g_esp-4;
    MEM32(f)=g_esi;
    thread_direct(f,0x47ce61,FC_ENTRY(fc_guest_crtlockinit));
    thread_query(f,0x47ce66,THREAD_TLS_ALLOC);
    player_sub(g_eax,UINT32_MAX);
    thread_put(THREAD_SLOT,g_eax);
    if (g_eax!=UINT32_MAX) {
        thread_allocate(f,0x47ce7a);
        if (g_esi) {
            g_eax=thread_word(THREAD_SLOT);
            THREAD_SERVICE(f,0x47ce8f,THREAD_TLS_SET,0,g_eax,g_esi);
            player_test(g_eax);
            if (g_eax) {
                thread_identify(f,0x47ce9a,0x47cea2);
                g_eax=1;
                goto done;
            }
        }
    }
    g_eax=0;
    player_test(0);
done:
    g_esi=MEM32(f);
    g_esp=f+8;
}

/* TlsGetValue clears the thread error. Both the warm path and first
   allocation restore the exact saved value before the caller resumes. */
void fc_guest_threadstate(void) {
    uint32_t f=g_esp-8;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    thread_query(f,0x47cee2,THREAD_GET_ERROR);
    g_edi=g_eax;
    g_eax=thread_word(THREAD_SLOT);
    THREAD_SERVICE(f,0x47cef0,THREAD_TLS_GET,0,g_eax);
    g_esi=g_eax;
    player_test(g_esi);
    uint32_t restore=0x47cf4f;
    if (!g_esi) {
        thread_allocate(f,0x47cf00);
        if (g_esi) {
            g_ecx=thread_word(THREAD_SLOT);
            THREAD_SERVICE(f,0x47cf16,THREAD_TLS_SET,0,g_ecx,g_esi);
            player_test(g_eax);
            if (g_eax) {
                thread_identify(f,0x47cf21,0x47cf29);
                restore=0x47cf39;
            }
        }
        if (restore==0x47cf4f) thread_require_state(f,0x47cf46);
    }
    THREAD_SERVICE(f,restore,THREAD_SET_ERROR,0,g_edi);
    g_eax=g_esi;
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_esp=f+12;
}

void fc_guest_threadrand(void) {
    thread_direct(g_esp,0x478bc0,FC_ENTRY(fc_guest_threadstate));
    uint32_t seed=thread_word(g_eax+THREAD_RANDOM_STATE);
    /* EDX exposes the high coefficient used in 214013 = 1 + 4*53503. */
    g_edx=seed*UINT32_C(53503);
    g_ecx=thread_next_seed(seed);
    thread_put(g_eax+THREAD_RANDOM_STATE,g_ecx);
    g_eax=thread_random_value(g_ecx);
    player_flags(FK_TEST,g_ecx>>16,0x7fff,0);
    g_esp+=4;
}

/* The caller supplies the game routine and its context. CreateThread
   receives the CRT worker address and this prepared record instead. */
void fc_guest_threadstart(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_esi;
    MEM32(f)=g_edi;
    g_edi=0;
    player_test(0);
    thread_allocate(f,0x4781e8);
    if (g_esi) {
        THREAD_CALL(f,0x4781f7,FC_ENTRY(fc_guest_threaddefaults),g_esi);
        thread_put(g_esi+THREAD_ROUTINE,MEM32(sp+12));
        thread_put(g_esi+THREAD_ARGUMENT,MEM32(sp+16));
        g_eax=MEM32(sp+20);
        g_edx=MEM32(sp+4);
        g_ecx=MEM32(sp+8);
        thread_put(g_esi+THREAD_HANDLE,UINT32_MAX);
        THREAD_SERVICE(f,0x47822e,THREAD_CREATE,0,g_edx,g_ecx,THREAD_ENTRY,g_esi,g_eax,MEM32(sp+24));
        player_test(g_eax);
        if (g_eax) goto done;
        thread_query(f,0x478238,THREAD_GET_ERROR);
        g_edi=g_eax;
    }
    /* Even an allocation failure takes the release(NULL) path. */
    THREAD_CALL(f,0x478241,FC_ENTRY(fc_guest_heaprelease),g_esi);
    player_test(g_edi);
    if (g_edi) THREAD_CALL(f,0x47824e,FC_ENTRY(fc_guest_filemaperror),g_edi);
    g_eax=0;
    player_test(0);
done:
    g_edi=MEM32(f);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_threadcleanup(void) {
    uint32_t sp=g_esp,f=sp-4;
    g_eax=thread_word(THREAD_SLOT);
    player_sub(g_eax,UINT32_MAX);
    if (g_eax!=UINT32_MAX) {
        MEM32(f)=g_esi;
        g_esi=MEM32(sp+4);
        player_test(g_esi);
        if (!g_esi) {
            THREAD_SERVICE(f,0x47cf78,THREAD_TLS_GET,0,g_eax);
            g_esi=g_eax;
            player_test(g_esi);
        }
        if (g_esi) {
            for (unsigned i=0;i<6;i++) {
                g_eax=thread_word(g_esi+thread_owned_field(i));
                player_test(g_eax);
                if (g_eax) THREAD_CALL(f,0x47cf8c+16*i,FC_ENTRY(fc_guest_heaprelease),g_eax);
            }
            THREAD_CALL(f,0x47cfe5,FC_ENTRY(fc_guest_heaprelease),g_esi);
        }
        g_eax=thread_word(THREAD_SLOT);
        THREAD_SERVICE(f,0x47cff5,THREAD_TLS_SET,0,g_eax,0);
        g_esi=MEM32(f);
    }
    g_esp=sp+4;
}

void fc_guest_threadfinish(void) {
    uint32_t sp=g_esp,f=sp-4;
    g_eax=thread_word(THREAD_END_HOOK);
    MEM32(f)=g_esi;
    player_test(g_eax);
    if (g_eax) thread_indirect(f,0x47831a,0,g_eax,NULL,0);
    thread_direct(f,0x47831c,FC_ENTRY(fc_guest_threadstate));
    g_esi=g_eax;
    player_test(g_esi);
    if (!g_esi) thread_require_state(f,0x478329);
    THREAD_CALL(f,0x478332,FC_ENTRY(fc_guest_threadcleanup),g_esi);
    g_eax=MEM32(sp+4);
    THREAD_SERVICE(f,0x47833f,THREAD_EXIT,0,g_eax);
    /* The preview's real ExitThread consumes this worker. Only a
       returning service shim can proceed through this epilogue. */
    g_esi=MEM32(f);
    g_esp=sp+4;
}
