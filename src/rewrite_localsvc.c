/* The local menu still owns readiness, shutdown, event and timer state.
   The original session interface is an input. These entries never acquire
   one or change the player's existing local-only startup and poll guards. */
#include "rewrite_localsvc_frame.h"

enum {
    LS_STATE=0x499624, LS_THREAD=0x499658, LS_THREAD_ID=0x49965c, LS_STOP=0x499660,
    LS_MENU=0x499a9c, LS_SETUP=0x511f80, LS_ROLE=0x511fa0, LS_NAMES=0x512000,
    LS_LINK=0x512040, LS_EVENT=0x512044, LS_PLAYER=0x512048, LS_OWNER=0x51204c,
    LS_NAME_TEXT=0x48706c, LS_UNKNOWN=0x4869fc, LS_HOST_TEXT=0x486aa4,
    LS_JOIN_TEXT=0x486ac0, LS_LEAVE_TEXT=0x486ad4,
    LS_CREATE_EVENT=0x514588, LS_CREATE_THREAD=0x51458c,
    LS_LENGTH=0x514590, LS_WAIT_BOTH=0x514594, LS_EXIT_THREAD=0x514598,
    LS_CLOSE=0x51459c, LS_SET_EVENT=0x5145a0, LS_ALLOC=0x5145a4,
    LS_FREE=0x5145a8, LS_WAIT_ONE=0x5145b0, LS_LOCK=0x5145b8, LS_COPY=0x5145c4,
    LS_HANDLE=0x5145cc, LS_UNLOCK=0x5145d0, LS_FORMAT=0x5146e8,
    LS_MILLISECONDS=0x514740, LS_INIT=0x51475c
};

void fc_guest_hassession(void) {
    uint32_t device=ls_word(LS_LINK);
    player_test(device);
    g_eax=localsvc_low(device,device!=0);
    g_esp+=4;
}

void fc_guest_sessionready(void) {
    uint32_t role=ls_word(LS_ROLE);
    unsigned ready=localsvc_ready(role);
    if (ready) ls_test8(role,16);
    else ls_test8(0,0);
    g_eax=localsvc_low(role,ready);
    g_esp+=4;
}

void fc_guest_sessionbit(void) {
    uint32_t owner=ls_word(LS_OWNER);
    /* The original increments all of EAX after assigning the low byte. */
    g_eax=localsvc_low(owner,!owner);
    player_flags(FK_INC,g_eax,1,0);
    ++g_eax;
    g_esp+=4;
}

void fc_guest_sessionlocked(void) {
    unsigned latch=ls_byte(LS_STATE)>>2;
    ls_test8(latch,1);
    g_eax=localsvc_low(g_eax,latch&1);
    g_esp+=4;
}

void fc_guest_markready(void) {
    uint32_t ready=ls_byte(LS_STATE);
    g_ecx=localsvc_low(g_ecx,MEM8(g_esp+4));
    g_eax=localsvc_low(g_eax,ready|g_ecx);
    ls_test8(g_eax,g_eax);
    ls_push(1);
    ls_push(g_eax);
    ls_put_byte(LS_STATE,g_eax);
    ls_call(0x401863,FC_ENTRY(fc_guest_rowmask));
    /* Allow the menu callback to alter the readiness flags. */
    unsigned joined=ls_byte(LS_STATE)&3;
    g_esp+=8;
    ls_cmp8(joined,3);
    g_ecx=(joined==3);
    g_eax=localsvc_low(g_eax,g_ecx);
    g_esp+=4;
}

void fc_guest_clearready(void) {
    g_ecx=localsvc_low(g_ecx,localsvc_clear_mask(MEM8(g_esp+4)));
    uint32_t ready=ls_byte(LS_STATE);
    ls_test8(ready,g_ecx);
    g_eax=localsvc_low(g_eax,ready&g_ecx);
    ls_push(1);
    ls_push(g_eax);
    ls_put_byte(LS_STATE,g_eax);
    ls_call(0x401898,FC_ENTRY(fc_guest_rowmask));
    ls_drop(8);
    g_esp+=4;
}

void fc_guest_locksession(void) {
    uint32_t setup=ls_word(LS_SETUP);
    ls_put(setup+12,2);
    ls_put_byte(LS_STATE,ls_byte(LS_STATE)|4);
    g_eax=ls_word(LS_ROLE)|32;
    ls_test8(g_eax,g_eax);
    ls_put(LS_ROLE,g_eax);
    g_esp+=4;
}

void fc_guest_sessionhost(void) {
    uint32_t role=ls_word(LS_LINK);
    if (role) role=ls_word(LS_OWNER);
    if (role) player_test(role);
    else ls_test8(0,0);
    g_eax=localsvc_low(role,role!=0);
    g_esp+=4;
}

void fc_guest_session_clock_60hz(void) {
    ls_service(0x405090,LS_MILLISECONDS);
    LocalSessionClock clock=localsvc_clock(g_eax);
    g_ecx=clock.scaled;
    g_edx=clock.reciprocal_hi;
    g_eax=clock.ticks;
    player_shift(g_eax,(g_edx>>5)&1);
    g_esp+=4;
}

/* Caller argument two is a full-word reliability mode. The original
   method addresses player zero even when argument one contains a peer. */
void fc_guest_postnotice(void) {
    uint32_t sp=g_esp;
    uint32_t size=MEM32(sp+16);
    ls_push(g_esi);
    g_esi=MEM32(sp+8);
    ls_push(size);
    uint32_t payload=MEM32(sp+12);
    g_eax=ls_word(LS_LINK);
    ls_push(payload);
    g_ecx=ls_word(g_eax);
    player_sub(g_esi,1);
    ls_push(g_esi==1);
    g_edx=ls_word(LS_PLAYER);
    ls_push(0);
    ls_push(g_edx);
    ls_push(g_eax);
    ls_service(0x405ab9,g_ecx+104);
    g_eax=localsvc_low(g_eax,1);
    g_esi=ls_pop();
    g_esp+=4;
}

void fc_guest_leavesession(void) {
    uint32_t sp=g_esp;
    ls_reserve(32);
    ls_push(g_ebx);
    ls_call(0x401034,FC_ENTRY(fc_guest_hassession));
    g_ebx=localsvc_low(g_ebx,g_eax);
    if ((uint8_t)g_ebx) {
        ls_test8(g_ebx,g_ebx);
        g_eax=sp-32;
        ls_push(4);
        ls_push(g_eax);
        ls_push(1);
        ls_push(1);
        MEM32(sp-32)=0x18;
        ls_call(0x401052,FC_ENTRY(fc_guest_postnotice));
        g_esp+=16;
    }
    unsigned reset=MEM8(sp+4);
    g_eax=localsvc_low(g_eax,reset);
    if (reset) {
        ls_test8(reset,reset);
        ls_put(LS_ROLE,UINT32_MAX);
    } else {
        g_eax=ls_word(LS_ROLE);
        ls_test8(g_eax,0xef);
        g_eax&=~16u;
        ls_put(LS_ROLE,g_eax);
    }
    ls_push(LS_LINK);
    ls_put_byte(LS_STATE,0);
    ls_call(0x401086,FC_ENTRY(fc_guest_closesession));
    g_esp+=4;
    if ((uint8_t)g_ebx) {
        g_eax=localsvc_low(g_eax,ls_byte(LS_MENU));
        if ((uint8_t)g_eax) {
            ls_test8(g_eax,g_eax);
            ls_call(0x40109b,FC_ENTRY(fc_guest_refreshmenu));
            /* The old EBX is the layout argument. Do not push another. */
            ls_call(0x4010a0,FC_ENTRY(fc_guest_menulayout));
        }
    }
    g_ebx=ls_pop();
    ls_drop(32);
    g_esp+=4;
}

void fc_guest_resetsession(void) {
    g_eax=localsvc_low(g_eax,MEM8(g_esp+4));
    ls_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        ls_push(1);
        ls_call(0x405a6a,FC_ENTRY(fc_guest_leavesession));
        ls_drop(4);
        ls_put(LS_OWNER,0);
        ls_put(LS_ROLE,UINT32_MAX);
        ls_put_byte(LS_STATE,0);
    }
    g_esp+=4;
}

/* Outgoing menu messages use a 32-byte local record. Only the leading
   words are live. Do not erase the remainder or the borrowed parent. */
static void ls_post_record(uint32_t site,uint32_t record,unsigned bytes) {
    ls_push(bytes);
    ls_push(record);
    ls_push(1);
    ls_push(1);
    ls_call(site,FC_ENTRY(fc_guest_postnotice));
    g_esp+=16;
}
void fc_guest_sendready(void) {
    ls_reserve(32);
    ls_call(0x4018b3,FC_ENTRY(fc_guest_sessionready));
    if ((uint8_t)g_eax) {
        uint32_t record=g_esp;
        g_eax=ls_word(LS_OWNER);
        uint32_t mask=ls_byte(LS_STATE);
        if (g_eax) {
            g_ecx=record;
            g_eax=localsvc_low(g_eax,mask);
            ls_and(g_eax,1);
            g_eax&=1;
            MEM32(record)=16;
            MEM32(record+4)=g_eax;
            ls_post_record(0x4018e4,record,8);
        } else {
            g_eax=record;
            g_edx=localsvc_low(g_edx,mask)>>1;
            ls_and(g_edx,1);
            g_edx&=1;
            MEM32(record)=21;
            MEM32(record+4)=g_edx;
            ls_post_record(0x401912,record,8);
        }
    }
    ls_drop(32);
    g_esp+=4;
}

void fc_guest_sendsetup(void) {
    uint32_t sp=g_esp;
    ls_reserve(32);
    ls_call(0x401923,FC_ENTRY(fc_guest_sessionready));
    if ((uint8_t)g_eax) {
        ls_test8(g_eax,g_eax);
        g_eax=MEM32(sp+4);
        g_ecx=MEM32(sp+8);
        g_edx=g_esp;
        MEM32(g_edx)=9;
        MEM32(g_edx+4)=g_eax;
        MEM32(g_edx+8)=g_ecx;
        ls_post_record(0x40194f,g_edx,12);
    }
    ls_drop(32);
    g_esp+=4;
}

/* Signal the waiter before reclaiming its handles. The session interface
   can change during any method, including the final release sequence. */
void fc_guest_closesession(void) {
    uint32_t sp=g_esp;
    g_eax=ls_word(LS_THREAD);
    ls_push(g_ebx);
    g_ebx=ls_word(LS_CLOSE);
    ls_push(g_esi);
    ls_push(g_edi);
    g_edi=0;
    if (g_eax) {
        player_sub(g_eax,0);
        g_eax=ls_word(LS_STOP);
        ls_push(g_eax);
        ls_service(0x4050ca,LS_SET_EVENT);
        g_ecx=ls_word(LS_THREAD);
        ls_push(UINT32_MAX);
        ls_push(g_ecx);
        ls_service(0x4050d9,LS_WAIT_ONE);
        g_edx=ls_word(LS_THREAD);
        ls_push(g_edx);
        ls_cached(0x4050e6,g_ebx);
        ls_put(LS_THREAD,0);
    }
    g_eax=ls_word(LS_STOP);
    if (g_eax) {
        player_sub(g_eax,0);
        ls_push(g_eax);
        ls_cached(0x4050f8,g_ebx);
        ls_put(LS_STOP,0);
    }
    g_esi=MEM32(sp+4);
    g_eax=ls_word(g_esi);
    if (g_eax) {
        g_ecx=ls_word(g_esi+8);
        player_sub(g_ecx,0);
        if (g_ecx) {
            g_edx=ls_word(g_eax);
            ls_push(g_ecx);
            ls_push(g_eax);
            ls_service(0x405115,g_edx+36);
            ls_put(g_esi+8,0);
        }
        g_eax=ls_word(g_esi);
        ls_push(g_eax);
        g_ecx=ls_word(g_eax);
        ls_service(0x405120,g_ecx+16);
        g_eax=ls_word(g_esi);
        ls_push(g_eax);
        g_edx=ls_word(g_eax);
        ls_service(0x405128,g_edx+8);
        ls_put(g_esi,0);
    }
    g_eax=ls_word(g_esi+4);
    if (g_eax) {
        player_sub(g_eax,0);
        ls_push(g_eax);
        ls_cached(0x405135,g_ebx);
        ls_put(g_esi+4,0);
    }
    g_edi=ls_pop();
    g_esi=ls_pop();
    g_eax=0;
    player_test(0);
    g_ebx=ls_pop();
    g_esp+=4;
}

static void ls_create_event(uint32_t site,uint32_t slot) {
    for (unsigned i=0;i<4;i++) ls_push(0);
    ls_cached(site,g_esi);
    player_test(g_eax);
    ls_put(slot,g_eax);
}

static void ls_create_waiter(void) {
    ls_push(LS_THREAD_ID);
    ls_push(0);
    ls_push(LS_LINK);
    ls_push(0x405180);
    ls_push(0);
    ls_push(0);
    ls_service(0x4059ef,LS_CREATE_THREAD);
    player_test(g_eax);
    ls_put(LS_THREAD,g_eax);
}

void fc_guest_initsession(void) {
    ls_push(g_esi);
    ls_push(0);
    ls_service(0x405983,LS_INIT);
    if ((int32_t)g_eax<0) {
        player_test(g_eax);
        ls_push(1);
        ls_call(0x40598f,FC_ENTRY(fc_guest_processexit));
        /* Only the offline service-return control continues here. */
        g_esp+=4;
    }
    g_eax=0;
    player_test(0);
    g_esi=ls_word(LS_CREATE_EVENT);
    ls_put(LS_LINK,0);
    ls_put(LS_EVENT,0);
    ls_put(LS_PLAYER,0);
    ls_put(LS_OWNER,0);
    ls_put(LS_LINK,0);
    ls_create_event(0x4059bc,LS_EVENT);
    if (g_eax) {
        ls_create_event(0x4059cf,LS_STOP);
        if (g_eax) ls_create_waiter();
    }
    if (!g_eax) {
        ls_push(LS_LINK);
        ls_call(0x405a03,FC_ENTRY(fc_guest_closesession));
        g_esp+=4;
        g_eax=localsvc_low(g_eax,0);
        ls_test8(0,0);
    } else {
        /* Player 2 begins at byte 31. Both unaligned dwords are single
           guest operands. The upper three bytes of EAX survive success. */
        g_ecx=ls_word(LS_NAME_TEXT+8);
        g_eax=ls_word(LS_NAME_TEXT);
        g_edx=ls_word(LS_NAME_TEXT+12);
        ls_put(LS_NAMES,g_ecx);
        g_ecx=ls_word(LS_NAME_TEXT+4);
        ls_put(LS_NAMES+31,g_eax);
        ls_put(LS_NAMES+4,g_edx);
        ls_put(LS_NAMES+35,g_ecx);
        ls_put(LS_ROLE,UINT32_MAX);
        g_eax=localsvc_low(g_eax,1);
    }
    g_esi=ls_pop();
    g_esp+=4;
}

static void ls_wait_pair(uint32_t site,uint32_t handles) {
    ls_push(UINT32_MAX);
    ls_push(0);
    ls_push(handles);
    ls_push(2);
    ls_cached(site,g_edi);
    player_test(g_eax);
}

void fc_guest_sessionwait(void) {
    uint32_t sp=g_esp,handles=sp-8;
    ls_reserve(8);
    g_ecx=ls_word(LS_STOP);
    ls_push(g_esi);
    g_esi=MEM32(sp+4);
    ls_push(g_edi);
    g_edi=ls_word(LS_WAIT_BOTH);
    g_eax=ls_word(g_esi+4);
    g_edx=handles;
    MEM32(handles)=g_eax;
    MEM32(handles+4)=g_ecx;
    /* The worker captures a pair once. Only event zero runs the drain
       routine. Shutdown, wait failure and other events all terminate. */
    ls_wait_pair(0x4051ab,handles);
    while (!g_eax) {
        ls_push(g_esi);
        ls_call(0x4051b2,FC_ENTRY(fc_guest_drainnotices));
        ls_drop(4);
        g_eax=handles;
        ls_wait_pair(0x4051c5,handles);
    }
    ls_push(0);
    ls_service(0x4051cd,LS_EXIT_THREAD);
    /* The original stdcall epilogue is observable with a returning stub. */
    g_edi=ls_pop();
    g_eax=0;
    g_esi=ls_pop();
    ls_drop(8);
    g_esp+=8;
}

/* Replacing a short buffer reloads GlobalHandle twice. Final cleanup
   caches the same import for its pair. The service must still run twice. */
static void ls_release_message(int final) {
    if (final) g_edi=ls_word(LS_HANDLE);
    ls_push(g_esi);
    if (final) ls_cached(0x4052b4,g_edi);
    else ls_service(0x405235,LS_HANDLE);
    ls_push(g_eax);
    ls_service(final?0x4052b7:0x40523c,LS_UNLOCK);
    ls_push(g_esi);
    if (final) ls_cached(0x4052be,g_edi);
    else ls_service(0x405243,LS_HANDLE);
    ls_push(g_eax);
    ls_service(final?0x4052c1:0x40524a,LS_FREE);
}

static uint32_t ls_receive_message(uint32_t sp) {
    g_eax=ls_word(g_ebp);
    ls_push(sp-8);
    ls_push(g_esi);
    ls_push(4);
    ls_push(sp-4);
    /* The receive service borrows the original context argument as its
       sender output. EBP, saved above, is now the sole context owner. */
    g_edx=sp+4;
    MEM32(g_edx)=0;
    MEM32(sp-4)=0;
    g_ecx=ls_word(g_eax);
    ls_push(g_edx);
    ls_push(g_eax);
    ls_service(0x405223,g_ecx+100);
    return g_eax;
}

static void ls_make_room(uint32_t sp) {
    player_sub(g_esi,0);
    if (g_esi) ls_release_message(0);
    g_eax=MEM32(sp-8);
    ls_push(g_eax);
    ls_push(0x42);
    ls_service(0x405257,LS_ALLOC);
    ls_push(g_eax);
    ls_service(0x40525e,LS_LOCK);
    g_esi=g_eax;
    if (!g_esi) g_edi=0x8007000eu;
    player_sub(g_edi,0x8877001eu);
}

void fc_guest_drainnotices(void) {
    uint32_t sp=g_esp;
    g_esp-=8;
    ls_push(g_ebx);
    ls_push(g_ebp);
    g_ebp=MEM32(sp+4);
    ls_push(g_esi);
    g_ebx=0;
    g_esi=0;
    g_eax=ls_word(g_ebp);
    MEM32(sp-8)=0;
    player_sub(g_eax,0);
    if (g_eax) {
        ls_push(g_edi);
        for (;;) {
            g_edi=ls_receive_message(sp);
            if (localsvc_is_retry(g_edi)) {
                ls_make_room(sp);
                if (localsvc_is_retry(g_edi)) continue;
            }
            player_sub(g_edi,0);
            if ((int32_t)g_edi<0) break;
            g_eax=MEM32(sp-8);
            if (g_eax>=4 && localsvc_receivable(g_eax,MEM32(sp+4))) {
                player_sub(0,0);
                g_ecx=MEM32(sp-4);
                ls_push(g_ecx);
                ls_push(g_ebx);
                ls_push(g_eax);
                ls_push(g_esi);
                ls_push(g_ebp);
                ls_call(0x405293,FC_ENTRY(fc_guest_sessionnotice));
                g_esp+=20;
            } else if (g_eax>=4) MEM32(sp+4)=0;
            /* The second comparison only falls through if a child
               violates EDI preservation after the earlier sign test. */
            player_sub(g_edi,0);
            if ((int32_t)g_edi<0) break;
        }
        player_sub(g_esi,0);
        if (g_esi) ls_release_message(1);
        g_edi=ls_pop();
    }
    g_eax=0;
    g_esi=ls_pop();
    g_ebp=ls_pop();
    g_ebx=ls_pop();
    ls_drop(8);
    g_esp+=4;
}

/* The paired menu forms use different name fields but the same allocation
   policy. Both invoke the format service with caller cleanup. */
static int ls_format_change(int joined) {
    uint32_t form=joined?LS_JOIN_TEXT:LS_LEAVE_TEXT;
    g_esi=ls_word(g_ecx+(joined?32:36));
    player_test(g_esi);
    if (!g_esi) g_esi=LS_UNKNOWN;
    g_edi=ls_word(LS_LENGTH);
    ls_push(g_esi);
    ls_cached(joined?0x405367:0x405319,g_edi);
    ls_push(form);
    g_ebx=g_eax;
    ls_cached(joined?0x405370:0x405322,g_edi);
    uint32_t bytes=g_ebx+g_eax+1;
    if (joined) g_ecx=bytes;
    else g_eax=bytes;
    ls_push(bytes);
    ls_push(0x42);
    ls_service(joined?0x405379:0x40532b,LS_ALLOC);
    ls_push(g_eax);
    ls_service(joined?0x405380:0x405332,LS_LOCK);
    player_test(g_eax);
    if (!g_eax) return 0;
    ls_push(g_esi);
    ls_push(form);
    ls_push(g_eax);
    ls_service(joined?0x405391:0x405347,LS_FORMAT);
    ls_drop(12);
    return 1;
}

static void ls_publish_owner(void) {
    ls_push(LS_HOST_TEXT);
    ls_service(0x4053bc,LS_LENGTH);
    ls_increment(g_eax);
    ++g_eax;
    ls_push(g_eax);
    ls_push(0x42);
    ls_service(0x4053c6,LS_ALLOC);
    ls_push(g_eax);
    ls_service(0x4053cd,LS_LOCK);
    player_test(g_eax);
    if (!g_eax) return;
    ls_push(LS_HOST_TEXT);
    ls_push(g_eax);
    ls_service(0x4053dd,LS_COPY);
    uint32_t context=MEM32(g_esp+16);
    ls_put(context+12,1);
    g_eax=ls_word(LS_ROLE);
    ls_test8(g_eax,0xf0);
    g_eax&=~15u;
    ls_put(LS_ROLE,g_eax);
}

static void ls_end_notice(void) {
    g_edi=ls_pop();
    g_esi=ls_pop();
    g_ebx=ls_pop();
    g_esp+=4;
}

/* Only a host change publishes the owner. The other messages keep
   their distinct reply slots even though they all return immediately. */
enum { LS_SESSION_LOST=0x31, LS_HOST_CHANGE=0x101, LS_LAST_UPDATE=0x103 };
static unsigned ls_notice_slot(uint32_t code) {
    if (code==LS_SESSION_LOST) return 0;
    if (code>=LS_HOST_CHANGE && code<=LS_LAST_UPDATE) return 1+code-LS_HOST_CHANGE;
    return 4;
}

void fc_guest_sessionnotice(void) {
    g_ecx=MEM32(g_esp+8);
    ls_push(g_ebx);
    ls_push(g_esi);
    ls_push(g_edi);
    g_eax=ls_word(g_ecx);
    player_sub(g_eax,33);
    if (g_eax>33) {
        uint32_t message=g_eax;
        g_eax-=LS_SESSION_LOST;
        player_sub(g_eax,LS_LAST_UPDATE-LS_SESSION_LOST);
        if (g_eax<=LS_LAST_UPDATE-LS_SESSION_LOST) {
            player_test(0);
            g_edx=ls_notice_slot(message);
            if (message==LS_HOST_CHANGE) {
                FC_LOCALSVC_RESUME(0x4053b7);
                ls_publish_owner();
            }
        }
    } else if (g_eax!=33) {
        uint32_t code=g_eax;
        player_sub(code,3);
        g_eax=code-3;
        if (g_eax) {
            player_sub(g_eax,2);
            g_eax-=2;
        }
        if (!g_eax && ls_format_change(code==3)) {
            ls_end_notice();
            return;
        }
    }
    FC_LOCALSVC_RESUME(0x4053fa);
    ls_end_notice();
}

void fc_guest_resume_sessionnotice_0(void) {
    ls_publish_owner();
    FC_LOCALSVC_RESUME(0x4053fa);
    ls_end_notice();
}

void fc_guest_resume_sessionnotice_1(void) { ls_end_notice(); }
