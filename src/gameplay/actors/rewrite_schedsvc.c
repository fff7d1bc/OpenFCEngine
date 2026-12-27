/* Active actor iteration, creation, retirement and contact processing. */
#include "core/play_session.h"
#include "native_schedsvc.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "actor_class.h"
#include "gameplay/scripts/native_commands.h"
#include "math/native_vector.h"
#include "rewrite_schedsvc_frame.h"
#include "native_actor_selection.h"
#include "gameplay/scripts/rewrite_message_layout.h"
#include "rewrite_actor_order.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"

#define ACTIVE_COUNT PC_ACTIVE_COUNT
#define ACTIVE_SLOTS PC_ACTIVE_SLOTS

/* Nearest actor and signed distance in units of 256. Method 13
   consumes this pair before the next search starts. */
enum { PC_CONTACT_NEAREST=136, PC_CONTACT_GAP=144 };

static inline void actor_send(uint32_t top,uint32_t site,uint32_t method,
                              uint32_t code,uint32_t actor,uint32_t a,uint32_t b) {
    MEM32(top-4)=b;
    MEM32(top-8)=a;
    MEM32(top-12)=actor;
    MEM32(top-16)=code;
    schedsvc_callback(site,method,top-20,4);
}

void fc_guest_palettephase(void) {
    FcPalettePulse p=fc_actor_pulse(schedsvc_word(0x511ee4));
    schedsvc_store(0x50e3c4,p.pulse);
    schedsvc_store(0x50e3c8,p.tint);
    schedsvc_store(0x50e3cc,p.full);
    g_eax=p.half;
    g_ecx=p.full;
    g_edx=p.tint;
    player_shift(p.full,0);
    g_esp+=4;
}

void fc_guest_broadcastactive(void) {
    /* Take the length once. Handlers can change the next array element. */
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    g_eax=schedsvc_word(ACTIVE_COUNT);
    MEM32(sp-8)=g_esi;
    g_esi=ACTIVE_SLOTS;
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        MEM32(sp-12)=g_edi;
        g_edi=MEM32(sp+12);
        MEM32(sp-16)=g_ebp;
        g_ebp=MEM32(sp+4);
        MEM32(sp-20)=g_ebx;
        g_ebx=MEM32(sp+8);
        MEM32(sp-4)=g_eax;
        do {
            g_eax=schedsvc_word(g_esi);
            g_esi+=4;
            g_ecx=schedsvc_word(g_eax+PC_ACTOR_ID);
            player_test(g_ecx);
            if (fc_active_identity(g_ecx))
                actor_send(sp-20,0x43a8f3,g_eax+PC_ACTOR_METHOD,g_ebp,g_eax,g_ebx,g_edi);
            g_eax=MEM32(sp-4);
            player_flags(FK_DEC,g_eax,1,g_flag_cf);
            MEM32(sp-4)=--g_eax;
        } while (g_eax);
        g_ebx=MEM32(sp-20);
        g_ebp=MEM32(sp-16);
        g_edi=MEM32(sp-12);
    }
    g_esi=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

static void process_actor_health(uint32_t top,uint32_t actor) {
    uint16_t health=(uint16_t)schedsvc_half(actor+PC_ACTOR_HEALTH);
    uint32_t flags=0;
    if (!fc_actor_dying(health)) flags=g_ecx=schedsvc_word(actor+PC_ACTOR_FLAGS);
    FcActiveUpdate update=fc_active_update(health,flags);
    if (update.event==FC_ACTIVE_DEATH) {
        fc_frame_cmp16(health,0);
        actor_send(top,0x43a939,actor+PC_ACTOR_METHOD,FC_ACTOR_DEATH_METHOD,actor,0,0);
    } else if (update.event==FC_ACTIVE_SIGNAL) {
        /* Consume the notice before looking up the damage channels.
           The publication callback can set another notice. */
        g_ecx=update.flags;
        schedsvc_store(actor+PC_ACTOR_FLAGS,g_ecx);
        uint8_t kind=(uint8_t)schedsvc_byte(actor+PC_ACTOR_DAMAGE_KIND);
        g_edx=fc_actor_signal_channel(g_edx,kind);
        g_ecx=fc_frame_low8(g_ecx,g_edx);
        fc_frame_test8(kind>>3,0x1e);
        SCHEDSVC_INVOKE(top,0x43a95f,FC_ENTRY(fc_guest_healthpublish),actor,g_edx);
    }
}

void fc_guest_processactive(void) {
    /* Unlike broadcast, reread the count as well as the next slot.
       Either callback can change the active list. */
    uint32_t sp=g_esp;
    g_eax=schedsvc_word(ACTIVE_COUNT);
    MEM32(sp-4)=g_edi;
    g_edi=0;
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        MEM32(sp-8)=g_esi;
        g_esi=ACTIVE_SLOTS;
        do {
            g_eax=schedsvc_word(g_esi);
            g_ecx=schedsvc_word(g_eax+PC_ACTOR_ID);
            if (fc_active_identity(g_ecx)) process_actor_health(sp-8,g_eax);
            g_eax=schedsvc_word(ACTIVE_COUNT);
            ++g_edi;
            g_esi+=4;
            player_sub(g_edi,g_eax);
        } while ((int32_t)g_edi<(int32_t)g_eax);
        g_esi=MEM32(sp-8);
    }
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_nearestcontact(void) {
    /* Deliver the recorded contact before clearing the pointer and
       resetting the search distance for the next update. */
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    g_eax=schedsvc_word(ACTIVE_COUNT);
    MEM32(sp-8)=g_ebx;
    g_ebx=0;
    MEM32(sp-12)=g_edi;
    player_sub(g_eax,0);
    g_edi=ACTIVE_SLOTS;
    if ((int32_t)g_eax>0) {
        MEM32(sp-16)=g_esi;
        MEM32(sp-20)=g_ebp;
        MEM32(sp-4)=g_eax;
        g_ebp=0x7f00;
        do {
            g_esi=schedsvc_word(g_edi);
            g_edi+=4;
            uint32_t uid=schedsvc_word(g_esi+PC_ACTOR_ID);
            player_sub(uid,0);
            if ((int32_t)uid>0) {
                uint32_t other=schedsvc_word(g_esi+PC_CONTACT_NEAREST);
                player_sub(other,0);
                if (other) {
                    actor_send(sp-20,0x43bf35,g_esi+PC_ACTOR_METHOD,FC_PAIR_NEAREST_METHOD,g_esi,0,0);
                    schedsvc_store(g_esi+PC_CONTACT_NEAREST,0);
                    schedsvc_store16(g_esi+PC_CONTACT_GAP,g_ebp);
                }
            }
            g_eax=MEM32(sp-4);
            player_flags(FK_DEC,g_eax,1,g_flag_cf);
            MEM32(sp-4)=--g_eax;
        } while (g_eax);
        g_ebp=MEM32(sp-20);
        g_esi=MEM32(sp-16);
    }
    g_edi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

static inline void link_actor(uint32_t actor,uint32_t previous_tail) {
    schedsvc_store(pc_actor_link_after(previous_tail),actor);
    schedsvc_store(PC_ACTOR_TAIL,actor);
    schedsvc_store(actor+PC_ACTOR_NEXT,0);
}

void fc_guest_appendactor(void) {
    g_ecx=schedsvc_word(PC_ACTOR_TAIL);
    g_eax=MEM32(g_esp+4);
    player_test(g_ecx);
    link_actor(g_eax,g_ecx);
    g_esp+=4;
}

/* Initialization can append other actors. Read the tail only after it
   returns and after writing the two scratch words that may alias fields.
   The plain constructors return the flags from discarding the argument. */
static inline void link_created_actor(uint32_t frame,uint32_t actor) {
    MEM32(frame-4)=actor;
    MEM32(frame-8)=RECOMP_RETADDR;
    g_ecx=schedsvc_word(PC_ACTOR_TAIL);
    link_actor(actor,g_ecx);
    player_add(frame-4,4);
}

void fc_guest_assignidentity(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    SCHEDSVC_INVOKE(sp,0x43adf5,FC_ENTRY(fc_guest_createactor),g_eax);
    g_eax=schedsvc_word(g_eax+PC_ACTOR_ID);
    g_esp=sp+4;
}

/* Allocate identities before initialization. An initializer sees its own
   number and may create more actors before this one reaches the list. */
static inline void assign_actor_serial(void) {
    uint32_t last=schedsvc_word(PC_ACTOR_SERIAL);
    player_flags(FK_INC,last,1,g_flag_cf);
    g_eax=last+1;
    schedsvc_store(PC_ACTOR_SERIAL,g_eax);
    schedsvc_store(g_esi+PC_ACTOR_ID,g_eax);
}

void fc_guest_allocactor(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    SCHEDSVC_INVOKE(sp-4,0x43ad48,FC_ENTRY(fc_guest_poolalloc),g_eax,3);
    g_esi=g_eax;
    assign_actor_serial();
    link_created_actor(sp-4,g_esi);
    g_eax=g_esi;
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static inline void make_actor(int ordered) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+4);
    /* Both factory entry points query the live descriptor for size,
       then read its current handler again after pool allocation. */
    actor_send(sp-8,ordered?0x43ae1e:0x43adae,g_edi,FC_ACTOR_SIZE_METHOD,0,0,0);
    SCHEDSVC_INVOKE(sp-8,ordered?0x43ae26:0x43adb6,FC_ENTRY(fc_guest_poolalloc),g_eax,3);
    g_esi=g_eax;
    g_eax=schedsvc_word(g_edi);
    schedsvc_store(g_esi+PC_ACTOR_METHOD,g_eax);
    MEM32(sp-12)=0;
    MEM32(sp-16)=g_edi;
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=FC_ACTOR_INIT_METHOD;
    assign_actor_serial();
    schedsvc_callback(ordered?0x43ae49:0x43add9,g_esi+PC_ACTOR_METHOD,sp-28,4);
    link_created_actor(sp-8,g_esi);
    if (ordered) {
        /* Read both fields from the linked actor. */
        uint32_t flags=schedsvc_word(g_esi+PC_ACTOR_FLAGS)|FC_ACTOR_ORDERED;
        player_test(flags);
        schedsvc_store(g_esi+PC_ACTOR_FLAGS,flags);
        g_eax=schedsvc_word(g_esi+PC_ACTOR_ID);
    } else g_eax=g_esi;
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_createactor(void) { make_actor(0); }
void fc_guest_createordered(void) { make_actor(1); }

static inline void increment_actor_count(uint32_t p) {
    uint32_t value=schedsvc_half(p);
    player_flags(FK_NARROW(FK_INC,16),value<<16,1u<<16,g_flag_cf);
    schedsvc_store16(p,value+1);
}

/* The four category slots use adjacent 16-bit counters for releases
   and requests. The CPU keeps its own copy after the controller state. */
static void request_remaining(void *ctx,uint16_t remaining) {
    (void)ctx;
    g_eax=fc_frame_low16(g_eax,remaining);
    schedsvc_store16(g_esi+PC_ORDER_REMAINING,g_eax);
}
static void request_live(void *ctx) {
    (void)ctx;
    increment_actor_count(g_esi+PC_ORDER_LIVE);
}
static uint32_t request_mode(void *ctx) {
    (void)ctx;
    g_edx=schedsvc_word(PC_SESSION);
    uint32_t mode=schedsvc_word(g_edx+PC_SESSION_MODE);
    player_sub(mode,FC_SESSION_ASSAULT);
    return mode;
}
static void request_create(void *ctx) {
    uint32_t frame=*(uint32_t *)ctx;
    g_eax=g_esi+PC_ORDER_REQUEST;
    SCHEDSVC_INVOKE(frame,0x44f56b,FC_ENTRY(fc_guest_createordered),g_eax);
}
static void request_action(void *ctx) {
    uint32_t frame=*(uint32_t *)ctx;
    g_ecx=schedsvc_word(g_esi+PC_ORDER_ACTION);
    SCHEDSVC_INVOKE(frame,0x44f57d,FC_ENTRY(fc_guest_mission_expression),g_ecx,0,UINT32_MAX,0);
}
static void request_credit(unsigned slot) {
    player_test(g_eax);
    uint32_t counters=g_eax;
    if (!counters) {
        g_eax=schedsvc_word(g_edi+PC_ACTOR_CAPTAIN_STATE);
        counters=g_eax+PC_ORDER_CPU_COUNTERS;
    }
    increment_actor_count(pc_order_counter(counters,slot,PC_ORDER_CREATED));
}
static int request_player(unsigned slot) {
    g_eax=schedsvc_word(pc_order_player(slot));
    player_test(g_eax);
    if (!g_eax) return 0;
    uint32_t side=schedsvc_byte(g_ecx+PC_ORDER_TEAM);
    uint32_t other=schedsvc_byte(g_eax+PC_ACTOR_TEAM);
    g_edx=fc_frame_low8(g_edx,side);
    g_ebx=fc_frame_low8(g_ebx,other);
    player_flags(FK_NARROW(FK_CMP,24),side<<24,other<<24,side<other);
    return side==other;
}
static void request_account(void *ctx) {
    (void)ctx;
    g_edi=schedsvc_word(PC_CAPTAIN_ACTOR);
    g_ecx=schedsvc_word(g_esi+PC_ORDER_TEMPLATE);
    int cpu=0;
    if (g_edi) {
        uint32_t side=schedsvc_byte(g_edi+PC_ACTOR_TEAM);
        uint32_t owner=schedsvc_byte(g_ecx+PC_ORDER_TEAM);
        g_edx=fc_frame_low8(g_edx,owner);
        cpu=side==owner;
    }
    enum FcOrderOwner owner=fc_request_owner(cpu,request_player);
    if (owner==FC_ORDER_NONE) return;
    if (owner==FC_ORDER_CPU) g_eax=0;
    else g_eax=schedsvc_word(g_eax+PC_ACTOR_PLAYER);
    g_edx=schedsvc_byte(g_ecx+PC_ORDER_KIND);
    FcOrderCategory category=fc_order_category((uint8_t)g_edx);
    g_ecx=category.index;
    player_sub(g_ecx,FC_ORDER_CATEGORIES-1);
    if (!category.valid) return;
    FC_SWITCH(0x44f58c+4*g_ecx);
    request_credit(g_ecx);
}
enum PcOrderPhase { PC_ORDER_ACCEPTED, PC_ORDER_ACCOUNTED };
static void request_finish(uint32_t frame,enum PcOrderPhase phase,uint16_t remaining) {
    FcActorOrder order={&frame,request_remaining,request_live,request_mode,
                        request_account,request_create,request_action};
    if (phase==PC_ORDER_ACCOUNTED) fc_finish_order(&order);
    else fc_commit_order(&order,remaining);
    g_ebx=MEM32(frame);
    g_edi=MEM32(frame+4);
    g_esi=MEM32(frame+8);
    g_esp=frame+16;
}
void fc_guest_requestactor(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=0;
    MEM32(sp-12)=UINT32_MAX;
    g_esi=schedsvc_word(g_eax+PC_ORDER_DESCRIPTOR);
    MEM32(sp-16)=0;
    g_ecx=schedsvc_word(g_esi+PC_ORDER_CONDITION);
    MEM32(sp-20)=g_ecx;
    schedsvc_call(0x44f482,FC_ENTRY(fc_guest_mission_expression),sp-24,4);
    player_test(g_eax);
    if (!g_eax) {
        g_esi=MEM32(sp-4);
        g_esp=sp+4;
        return;
    }
    uint32_t remaining=schedsvc_half(g_esi+PC_ORDER_REMAINING);
    g_eax=fc_frame_low16(g_eax,remaining);
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_ebx;
    request_finish(sp-12,PC_ORDER_ACCEPTED,(uint16_t)remaining);
}
/* Each continuation has already processed remaining uses and live count. */
void fc_guest_resume_requestactor_0(void) { request_credit(0); request_finish(g_esp,PC_ORDER_ACCOUNTED,0); }
void fc_guest_resume_requestactor_1(void) { request_credit(1); request_finish(g_esp,PC_ORDER_ACCOUNTED,0); }
void fc_guest_resume_requestactor_2(void) { request_credit(2); request_finish(g_esp,PC_ORDER_ACCOUNTED,0); }
void fc_guest_resume_requestactor_3(void) { request_credit(3); request_finish(g_esp,PC_ORDER_ACCOUNTED,0); }
void fc_guest_resume_requestactor_4(void) { request_finish(g_esp,PC_ORDER_ACCOUNTED,0); }

/* Releasing a player order zeroes the strategy countdown. This store
   leaves both the movement target and the weapon target alone. */
static inline void clear_captain_countdown(int even) {
    g_eax=schedsvc_word(PC_CAPTAIN_ACTOR);
    player_sub(g_eax,g_edi);
    if (g_eax) {
        uint32_t state=schedsvc_word(g_eax+PC_ACTOR_CAPTAIN_STATE);
        if (even) g_ecx=state;
        else g_eax=state;
        schedsvc_store16(state+PC_CAPTAIN_COUNTDOWN,g_edi);
    }
}
static void release_credit(unsigned slot) {
    player_sub(g_eax,g_edi);
    if (g_eax!=g_edi) {
        increment_actor_count(pc_order_counter(g_eax,slot,PC_ORDER_RELEASED));
        clear_captain_countdown(!(slot&1));
    } else {
        player_sub(g_esi,g_edi);
        if (g_esi!=g_edi) {
            g_esi=schedsvc_word(g_esi+PC_ACTOR_CAPTAIN_STATE);
            increment_actor_count(pc_order_counter(g_esi+PC_ORDER_CPU_COUNTERS,slot,PC_ORDER_RELEASED));
        }
    }
}
static void release_category(void) {
    g_ebx=schedsvc_byte(g_ecx+PC_ORDER_KIND);
    FcOrderCategory category=fc_order_category((uint8_t)g_ebx);
    g_ecx=category.index;
    player_sub(g_ecx,FC_ORDER_CATEGORIES-1);
    if (!category.valid) return;
    FC_SWITCH(0x44f25c+4*g_ecx);
    release_credit(g_ecx);
}
static void release_player(void) {
    g_eax=schedsvc_word(g_eax+PC_ACTOR_PLAYER);
    release_category();
}
static void release_match(void) {
    /* Release scans the whole table, even when a previous descriptor
       had the same ID. The 16-bit actor code compares with a full word. */
    g_eax=schedsvc_word(g_ebp);
    g_ebp+=4;
    g_eax=schedsvc_word(g_eax+PC_ORDER_DESCRIPTOR);
    g_ecx=schedsvc_word(g_eax+PC_ORDER_TEMPLATE);
    uint32_t code=schedsvc_word(g_ecx);
    player_sub(code,g_edx);
    if (code!=g_edx) return;
    uint32_t live=schedsvc_half(g_eax+PC_ORDER_LIVE);
    schedsvc_store16(g_eax+PC_ORDER_LIVE,live-1);
    g_eax=schedsvc_word(PC_SESSION);
    uint32_t mode=schedsvc_word(g_eax+PC_SESSION_MODE);
    player_sub(mode,FC_SESSION_ASSAULT);
    if (mode!=FC_SESSION_ASSAULT) return;
    g_esi=schedsvc_word(PC_CAPTAIN_ACTOR);
    int first_match;
    if (g_esi) {
        uint32_t cpu=schedsvc_byte(g_esi+PC_ACTOR_TEAM);
        uint32_t owner=schedsvc_byte(g_ecx+PC_ORDER_TEAM);
        first_match=cpu==owner;
    } else {
        g_eax=schedsvc_word(pc_order_player(0));
        uint32_t owner=schedsvc_byte(g_ecx+PC_ORDER_TEAM);
        first_match=owner==schedsvc_byte(g_eax+PC_ACTOR_TEAM);
    }
    enum FcOrderOwner recipient=fc_release_owner(g_esi!=0,first_match);
    if (recipient==FC_ORDER_CPU) {
        g_eax=0;
        release_category();
        return;
    }
    if (g_esi || recipient==FC_ORDER_SECOND)
        g_eax=schedsvc_word(pc_order_player(recipient==FC_ORDER_SECOND));
    release_player();
}
static void release_scan(uint32_t frame,int need_entry) {
    for (;;) {
        if (need_entry) release_match();
        g_eax=MEM32(frame+20);
        player_flags(FK_DEC,g_eax,1,g_flag_cf);
        MEM32(frame+20)=--g_eax;
        if (!g_eax) break;
        need_entry=1;
    }
    g_ebx=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_edi=MEM32(frame+8);
    g_ebp=MEM32(frame+12);
    g_esp=frame+20;
}
void fc_guest_releaseactor(void) {
    uint32_t sp=g_esp;
    g_eax=schedsvc_word(PC_ORDER_TABLE);
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_edi;
    g_ebp=g_eax+4;
    g_eax=schedsvc_word(g_eax);
    g_edi=0;
    g_edx=schedsvc_half(g_ecx+PC_ACTOR_NUMBER);
    player_sub(g_eax,0);
    if ((int32_t)g_eax<=0) {
        g_edi=MEM32(sp-8);
        g_ebp=MEM32(sp-4);
        g_esp=sp+4;
        return;
    }
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_ebx;
    MEM32(sp+4)=g_eax;
    release_scan(sp-16,1);
}
void fc_guest_resume_releaseactor_0(void) { release_scan(g_esp,1); }
void fc_guest_resume_releaseactor_1(void) { release_player(); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_2(void) { release_category(); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_3(void) { release_credit(0); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_4(void) { release_credit(1); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_5(void) { release_credit(2); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_6(void) { clear_captain_countdown(1); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_7(void) { release_credit(3); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_8(void) { clear_captain_countdown(0); release_scan(g_esp,0); }
void fc_guest_resume_releaseactor_9(void) { release_scan(g_esp,0); }

void fc_guest_clearactors(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=schedsvc_word(PC_ACTOR_HEAD);
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=FC_COMMAND_RETIRING;
        do {
            g_eax=schedsvc_word(g_esi+PC_ACTOR_ID);
            if (g_eax) {
                g_edx=schedsvc_word(g_esi+PC_ACTOR_FLAGS)|g_edi;
                player_test(g_edx);
                schedsvc_store(g_esi+PC_ACTOR_FLAGS,g_edx);
                SCHEDSVC_INVOKE(sp-8,0x43a891,FC_ENTRY(fc_guest_retireactor),g_esi);
            }
            /* A retirement script can append to the list being cleared. */
            g_esi=schedsvc_word(g_esi+PC_ACTOR_NEXT);
            player_test(g_esi);
        } while (g_esi);
        g_edi=MEM32(sp-8);
    }
    schedsvc_call(0x43a8a0,FC_ENTRY(fc_guest_sweepactors),sp-8,0);
    g_eax=0;
    player_test(0);
    schedsvc_store(PC_ACTOR_SERIAL,0);
    schedsvc_store(PC_PLAYER_ACTORS,0);
    g_esi=MEM32(sp-4);
    schedsvc_store(PC_PLAYER_ACTORS+4,0);
    g_esp=sp+4;
}

/* ESI is the retired actor, EDI the preceding survivor. Release an
   order before notifying the actor. Reconnect using the link now on
   the actor, since either callback may have appended another actor. */
static void release_swept_actor(uint32_t top) {
    uint32_t flags=schedsvc_word(g_esi+PC_ACTOR_FLAGS);
    player_flags(FK_TEST,flags,g_ebp,0);
    if (flags&g_ebp) SCHEDSVC_INVOKE(top,0x43ae96,FC_ENTRY(fc_guest_releaseactor),g_esi);
    actor_send(top,0x43aea5,g_esi+PC_ACTOR_METHOD,FC_ACTOR_RELEASE_METHOD,g_esi,0,0);
    g_eax=schedsvc_word(g_esi+PC_ACTOR_NEXT);
    schedsvc_store(pc_actor_link_after(g_edi),g_eax);
    player_test(g_eax);
    if (!g_eax) schedsvc_store(PC_ACTOR_TAIL,g_edi);
    SCHEDSVC_INVOKE(top,0x43aec5,FC_ENTRY(fc_guest_poolfree),g_esi);
}

void fc_guest_sweepactors(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=schedsvc_word(PC_ACTOR_HEAD);
    MEM32(sp-8)=g_edi;
    g_edi=0;
    player_test(g_ebx);
    if (g_ebx) {
        MEM32(sp-12)=g_esi;
        MEM32(sp-16)=g_ebp;
        g_ebp=FC_ACTOR_ORDERED;
        do {
            /* Traverse the original next link. An ID with source tags
               still counts as live here. Only zero initiates release. */
            g_esi=g_ebx;
            g_ebx=schedsvc_word(g_esi+PC_ACTOR_NEXT);
            g_eax=schedsvc_word(g_esi+PC_ACTOR_ID);
            if (g_eax) g_edi=g_esi;
            else release_swept_actor(sp-16);
            player_test(g_ebx);
        } while (g_ebx);
        g_ebp=MEM32(sp-16);
        g_esi=MEM32(sp-12);
    }
    g_edi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* The small eight-entry ring is per player. Each entry remembers both
   a pointer and a serial, since the actor pool reuses addresses. */
static inline void remember_contact(uint32_t first,uint32_t second) {
    uint32_t source=second,other=first;
    if (schedsvc_byte(first+PC_ACTOR_CLASS)==FC_CLASS_PLAYER) { source=first; other=second; }
    uint32_t profile=schedsvc_word(source+PC_ACTOR_PLAYER);
    uint32_t ring=pc_contact_ring(schedsvc_i8(profile+PC_PLAYER_INDEX));
    FcContactInsert entry=fc_contact_insert((uint8_t)schedsvc_byte(ring));
    uint32_t at=pc_contact_entry(ring,entry.slot);
    schedsvc_store8(ring,entry.next);
    uint32_t id=schedsvc_word(other+PC_ACTOR_ID);
    schedsvc_store(at+PC_CONTACT_ACTOR,other);
    schedsvc_store(at+PC_CONTACT_ID,id);
}

static inline void nearest_actor(uint32_t actor,uint32_t other,uint32_t distance) {
    uint32_t previous=schedsvc_i16(actor+PC_CONTACT_GAP);
    player_sub(previous,distance);
    if ((int32_t)previous<=(int32_t)distance) return;
    uint32_t flags=schedsvc_word(other+PC_ACTOR_FLAGS);
    player_flags(FK_TEST,flags,g_edx,0);
    if (flags&FC_PAIR_NEIGHBOR) {
        schedsvc_store16(actor+PC_CONTACT_GAP,distance);
        schedsvc_store(actor+PC_CONTACT_NEAREST,other);
    }
}

/* Shape sizes use compact units. Only strict overlap on both axes
   reaches the model test. Leave its hit mask in EBX for delivery. */
static inline void contact_shapes(uint32_t sp,uint32_t first_shape,uint32_t second_shape,
                                  uint32_t horizontal,uint32_t vertical) {
    g_edx=second_shape;
    g_eax=first_shape;
    g_ecx=horizontal-(schedsvc_i16(second_shape+PC_SHAPE_RADIUS)<<4);
    g_edi=schedsvc_i16(first_shape+PC_SHAPE_RADIUS)<<4;
    g_ecx-=g_edi;
    if ((int32_t)g_ecx>=0) return;
    g_ebp=fc_magnitude32(vertical);
    g_ebp-=schedsvc_i16(second_shape+PC_SHAPE_HEIGHT)<<4;
    g_ecx=schedsvc_i16(first_shape+PC_SHAPE_HEIGHT)<<4;
    player_sub(g_ebp,g_ecx);
    g_ebp-=g_ecx;
    if ((int32_t)g_ebp>=0) return;
    SCHEDSVC_INVOKE(sp-20,0x450338,FC_ENTRY(fc_guest_modeloverlap),g_eax,g_edx);
    g_ebx=g_eax;
}

/* Method 11 puts the recipient's contact mask in the high half. It
   can describe several parts or a radial hit. The first delivery can
   change the hit word used to build the reply. */
static inline void deliver_contact(uint32_t sp) {
    g_edi=MEM32(sp+8);
    g_esi=MEM32(sp+4);
    player_test(g_ebx);
    actor_send(sp-20,0x450353,g_esi+PC_ACTOR_METHOD,FC_HIT_CONTACT,g_esi,g_edi,g_ebx);
    /* Leave the shifted word in EBX for the second callback. */
    g_edx=fc_pair_other_hit(g_ebx);
    g_ebx<<=16;
    player_test(g_edx);
    actor_send(sp-20,0x450368,g_edi+PC_ACTOR_METHOD,FC_HIT_CONTACT,g_edi,g_esi,g_edx);
}

/* Even pairs without a shape hit can supply the next nearest query. */
static inline void track_neighbors(uint32_t sp) {
    g_ecx=MEM32(sp+4);
    g_eax=MEM32(sp+8);
    g_edx=FC_PAIR_NEIGHBOR;
    g_esi=fc_shift_signed(g_esi,8);
    nearest_actor(g_ecx,g_eax,g_esi);
    nearest_actor(g_eax,g_ecx,g_esi);
}

/* Test the horizontal gap before reading either height. Reuse that
   approximation as one leg of the 3D test, including its rounding. */
void fc_guest_contactpair(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    fc_frame_save(sp-4);
    uint32_t first=MEM32(sp+4),second=MEM32(sp+8);
    uint32_t a=first+PC_ACTOR_MODEL,b=second+PC_ACTOR_MODEL;
    uint32_t x2=schedsvc_word(b+PC_SHAPE_X);
    uint32_t x1=schedsvc_word(a+PC_SHAPE_X);
    uint32_t z2=schedsvc_word(b+PC_SHAPE_Z);
    uint32_t z1=schedsvc_word(a+PC_SHAPE_Z);
    FcApproximation flat=fc_distance2(x1-x2,z1-z2);
    uint32_t horizontal=flat.major+flat.correction;
    uint32_t radius=schedsvc_word(a+PC_SHAPE_VOLUME_RADIUS);
    g_eax=schedsvc_word(b+PC_SHAPE_VOLUME_RADIUS);
    radius+=g_eax;
    g_edx=horizontal-radius;
    player_sub(g_edx,FC_PAIR_RANGE);
    if (!fc_pair_in_range(g_edx)) {
        /* The caller can see the saved words. None of the saved
           registers have changed yet, so no restore is needed. */
        g_esp=sp+4;
        return;
    }
    g_ecx=horizontal;
    uint32_t vertical=schedsvc_word(a+PC_SHAPE_Y);
    vertical-=schedsvc_word(b+PC_SHAPE_Y);
    MEM32(sp-4)=vertical;
    FcApproximation space=fc_distance2(vertical,horizontal);
    g_edx=space.major;
    g_eax=space.minor;
    uint32_t gap=space.major+space.correction-radius;
    player_sub(gap,FC_PAIR_RANGE);
    if (!fc_pair_in_range(gap)) {
        /* The height replaced saved ECX on this path. */
        g_ecx=vertical;
        g_esp=sp+4;
        return;
    }

    FcPairApproach approach=fc_pair_approach(MEM32(sp+12),gap);
    g_ebx=0;
    if (approach.remember) {
        remember_contact(first,second);
        vertical=MEM32(sp-4);
    }
    g_esi=approach.nearest_gap;
    if (approach.test_shapes) contact_shapes(sp,a,b,horizontal,vertical);
    if (g_ebx) deliver_contact(sp);
    else track_neighbors(sp);
    fc_frame_return(sp-4);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Compare each pair once in a cell. On a shared boundary the second
   list starts from its head for every actor in the first. Cache links
   before either contact callback can modify the list. */
static inline void bucket_pairs(int across) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    fc_frame_save(sp-4);
    do {
        g_eax=MEM32(sp+4);
        if (across) g_ebp=MEM32(sp+8);
        g_ebx=schedsvc_word(g_eax);
        g_eax=schedsvc_word(g_eax+4);
        MEM32(sp+4)=g_eax;
        MEM32(sp-4)=schedsvc_word(g_ebx+PC_ACTOR_FLAGS);
        if (!across) {
            g_ebp=g_eax;
            player_test(g_eax);
            if (!g_ebp) break;
        }
        do {
            uint32_t first_flags=MEM32(sp-4);
            if (across) g_eax=first_flags;
            else g_ecx=first_flags;
            g_esi=schedsvc_word(g_ebp);
            g_ebp=schedsvc_word(g_ebp+4);
            g_edi=first_flags|schedsvc_word(g_esi+PC_ACTOR_FLAGS);
            if (!fc_pair_candidate(g_edi)) continue;
            if (first_flags&FC_PAIR_QUERY) {
                player_flags(FK_TEST,first_flags,FC_PAIR_QUERY,0);
                actor_send(sp-20,across?0x450413:0x450146,g_ebx+PC_ACTOR_METHOD,
                           FC_PAIR_QUERY_METHOD,g_ebx,g_esi,0);
                if (!g_eax) continue;
            }
            /* The first callback may have changed the second actor.
               Reread its query bit while retaining the original pair mask. */
            uint32_t second_flags=schedsvc_word(g_esi+PC_ACTOR_FLAGS);
            player_flags(FK_TEST,second_flags,FC_PAIR_QUERY,0);
            if (second_flags&FC_PAIR_QUERY) {
                actor_send(sp-20,across?0x45042c:0x45015f,g_esi+PC_ACTOR_METHOD,
                           FC_PAIR_QUERY_METHOD,g_esi,g_ebx,0);
                player_test(g_eax);
                if (!g_eax) continue;
            }
            SCHEDSVC_INVOKE(sp-20,across?0x450439:0x45016c,FC_ENTRY(fc_guest_contactpair),g_ebx,g_esi,g_edi);
        } while (g_ebp);
        g_eax=MEM32(sp+4);
        player_test(g_eax);
    } while (g_eax);
    fc_frame_return(sp-4);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_withinbucket(void) { bucket_pairs(0); }
void fc_guest_acrossbuckets(void) { bucket_pairs(1); }

/* Each byte names the first linked node for a cell. On a nonempty
   cell visit its list, then only the neighbors later in scan order.
   Right, below, below-right, below-left is significant to callbacks. */

static inline uint32_t cell_at(uint32_t top,uint32_t address) {
    uint32_t index=schedsvc_byte(address);
    g_eax=fc_frame_low8(g_eax,index);
    MEM8(top+16)=index;
    if (index) player_flags(FK_TEST,MEM32(top+16),0xff,0);
    return index;
}

static inline void first_in_cell(uint32_t top,uint32_t site,uint32_t index) {
    g_edi=pc_grid_node(index);
    SCHEDSVC_INVOKE(top,site,FC_ENTRY(fc_guest_withinbucket),g_edi);
}

/* Register pairs follow the three ways the PC passes a neighbor node. */
static inline void visit_neighbor(uint32_t top,uint32_t address,uint32_t site,
                                  uint32_t *index_reg,uint32_t *node_reg) {
    uint32_t next=cell_at(top,address);
    if (!next) return;
    *index_reg=next;
    *node_reg=pc_grid_node(next);
    SCHEDSVC_INVOKE(top,site,FC_ENTRY(fc_guest_acrossbuckets),g_edi,*node_reg);
}

void fc_guest_contactgrid(void) {
    uint32_t sp=g_esp,top=sp-36;
    g_eax=schedsvc_word(PC_GRID_HEIGHT)-1;
    fc_frame_save(sp-20);
    g_ebp=schedsvc_word(PC_GRID_WIDTH);
    g_esi=schedsvc_word(PC_GRID_CELLS);
    if ((int32_t)g_eax>0) {
        g_ecx=g_ebp-2;
        MEM32(top+28)=g_eax;
        MEM32(top+20)=g_ecx;
        do {
            uint32_t first=cell_at(top,g_esi);
            if (first) {
                g_edx=first;
                first_in_cell(top,0x44fe8c,first);
                visit_neighbor(top,g_esi+1,0x44feb1,&g_eax,&g_ecx);
                visit_neighbor(top,g_esi+g_ebp,0x44fed8,&g_edx,&g_eax);
                visit_neighbor(top,g_esi+g_ebp+1,0x44feff,&g_ecx,&g_edx);
            }
            ++g_esi;
            g_eax=MEM32(top+20);
            if ((int32_t)g_eax>0) {
                g_ebx=g_esi+g_ebp;
                MEM32(top+32)=1-g_ebp;
                MEM32(top+24)=g_eax;
                do {
                    uint32_t index=cell_at(top,g_esi);
                    if (index) {
                        g_ecx=index;
                        first_in_cell(top,0x44ff4b,index);
                        g_edx=MEM32(top+32);
                        visit_neighbor(top,g_ebx+g_edx,0x44ff74,&g_eax,&g_ecx);
                        visit_neighbor(top,g_ebx,0x44ff99,&g_edx,&g_eax);
                        visit_neighbor(top,g_esi+g_ebp+1,0x44ffc0,&g_ecx,&g_edx);
                        visit_neighbor(top,g_ebx-1,0x44ffe5,&g_eax,&g_ecx);
                    }
                    ++g_esi;
                    ++g_ebx;
                    g_eax=--MEM32(top+24);
                } while (g_eax);
            }
            uint32_t last=cell_at(top,g_esi);
            if (last) {
                g_edx=last;
                first_in_cell(top,0x45001a,last);
                visit_neighbor(top,g_esi+g_ebp,0x450040,&g_eax,&g_ecx);
                visit_neighbor(top,g_esi+g_ebp-1,0x450067,&g_edx,&g_eax);
            }
            ++g_esi;
            g_eax=--MEM32(top+28);
        } while (g_eax);
    }
    for (--g_ebp;(int32_t)g_ebp>0;--g_ebp,++g_esi) {
        uint32_t index=cell_at(top,g_esi);
        if (index) {
            g_ecx=index;
            first_in_cell(top,0x4500a0,index);
            visit_neighbor(top,g_esi+1,0x4500c6,&g_edx,&g_eax);
        }
    }
    uint32_t last=cell_at(top,g_esi);
    if (last) {
        g_ecx=last;
        g_edx=pc_grid_node(last);
        SCHEDSVC_INVOKE(top,0x4500ee,FC_ENTRY(fc_guest_withinbucket),g_edx);
    }
    fc_frame_return(sp-20);
    player_add(sp-20,20);
    g_esp=sp+4;
}

void fc_guest_preparecontacts(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_world_update();
#endif
    uint32_t sp=g_esp;
    g_eax=schedsvc_word(0x511f80);
    schedsvc_store(PC_VIEW_COUNTS+4,0);
    schedsvc_store(PC_VIEW_COUNTS,0);
    MEM32(sp-4)=g_esi;
    g_ecx=schedsvc_word(g_eax+0x5c);
    MEM32(sp-8)=g_edi;
    FcContactArea area;
    if (g_ecx==1) {
        uint32_t grid=schedsvc_word(PC_TERRAIN_GRID);
        uint32_t width=schedsvc_word(0x4a3038);
        uint32_t edge=schedsvc_word(grid+PC_TERRAIN_BORDER);
        uint32_t height=schedsvc_word(0x4a303c);
        uint32_t border=4*edge-4;
        area=(FcContactArea){border,border,width-2*border,height-16};
    } else {
        uint32_t single=schedsvc_word(0x511f50);
        uint32_t origin=schedsvc_word(PC_VIEW_ORIGINS),z=0,x=0;
        if (single!=1) {
            z=schedsvc_byte(PC_VIEW_ORIGINS+2);
            x=schedsvc_byte(PC_VIEW_ORIGINS+3);
        }
        area=fc_contact_area(origin,z,x,single==1);
    }
    g_eax=area.z;
    g_esi=area.width;
    g_edx=(area.height*area.width)>>2;
    schedsvc_store(PC_GRID_HEIGHT,area.height);
    schedsvc_store(PC_GRID_X,area.x);
    schedsvc_store(PC_GRID_Z,area.z);
    schedsvc_store(PC_GRID_WIDTH,area.width);
    g_ecx=g_edx;
    if (g_ecx) {
        g_edi=schedsvc_word(PC_GRID_CELLS);
        g_eax=0;
        MEMSET32((void*)ADDR(g_edi),0,g_ecx);
        g_edi+=4*g_ecx;
        g_ecx=0;
    }
    uint32_t players=schedsvc_word(PC_PLAYER_COUNT);
    player_sub(players,1);
    if (players==1) schedsvc_call(0x44fe19,FC_ENTRY(fc_guest_viewbounds),sp-12,0);
    else schedsvc_call(0x44fe20,FC_ENTRY(fc_guest_splitgrid),sp-12,0);
    for (g_eax=PC_CONTACT_RINGS;g_eax<PC_CONTACT_RING_END;g_eax+=PC_CONTACT_RING_BYTES)
        schedsvc_store8(g_eax,0);
    player_sub(g_eax,PC_CONTACT_RING_END);
    schedsvc_call(0x44fe37,FC_ENTRY(fc_guest_contactgrid),sp-12,0);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

typedef struct { uint32_t z,x,size; } LocalView;

static inline int camera_owns(uint32_t actor,uint32_t kind,unsigned view) {
    if (kind!=FC_CLASS_PLAYER_PROXY) return 0;
    uint32_t player=schedsvc_word(actor+PC_PROXY_OWNER);
    uint32_t config=schedsvc_word(player+PC_ACTOR_PLAYER);
    return schedsvc_byte(config+PC_PLAYER_INDEX)==view;
}

/* Return the coarse tile mask, retaining the exact subcell test for
   physics. The second viewport draws an actor for any nonempty mask
   in that tile, even when the exact bit is clear. */
static inline uint32_t camera_mask(unsigned view,const LocalView *cam,
                                    uint32_t x,uint32_t z,uint32_t radius,int *exact) {
    z=fc_contact_edge(z,cam->z,radius);
    x=fc_contact_edge(x,cam->x,radius);
    uint32_t origin=view?0:schedsvc_word(PC_VIEW_ORIGINS);
    uint32_t ox=view?schedsvc_byte(PC_VIEW_ORIGINS+3):((origin>>8)&255);
    uint32_t row=fc_view_tile(x,ox);
    if (row>=FC_VIEW_TILES) return 0;
    uint32_t oz=view?schedsvc_byte(PC_VIEW_ORIGINS+2):(origin&255);
    uint32_t column=fc_view_tile(z,oz);
    if (column>=FC_VIEW_TILES) return 0;
    uint32_t mask=schedsvc_word(pc_view_record(view,row,column));
    *exact=(mask&fc_contact_bit(x,z))!=0;
    return mask;
}

static inline uint32_t insert_contact(FcContactArea area,uint32_t node,
                                      uint32_t actor,uint32_t x,uint32_t z,int visible,
                                      uint32_t frame) {
    uint32_t flags=schedsvc_word(actor+PC_ACTOR_FLAGS);
    if (!fc_contact_eligible(flags,visible)) return node;
    uint32_t column=fc_view_cell(z,area.z);
    if (!fc_view_contains(column,area.width)) return node;
    uint32_t row=fc_view_cell(x,area.x);
    if (!fc_view_contains(row,area.height)) return node;
    uint32_t cell=schedsvc_word(PC_GRID_CELLS)+row*area.width+column;
    uint32_t head=schedsvc_byte(cell);
    /* Only the cell head is a byte. Keep the PC node address arithmetic
       even at index 256, where it reaches the cached camera coordinates.
       All addresses below belong to guest memory. */
    schedsvc_store8(cell,node);
    MEM8(frame+84)=head;
    MEM32(frame+32)=pc_grid_node(node+1);
    MEM32(frame+36)=node+1;
    schedsvc_store(pc_grid_node(node),actor);
    schedsvc_store(pc_grid_node(node)+4,head?pc_grid_node(head):0);
    return node+1;
}

void fc_guest_splitgrid(void) {
    uint32_t sp=g_esp;
    LocalView cams[2];
    FcContactArea area;
    cams[0].z=schedsvc_word(PC_VIEW_CENTERS);
    cams[0].x=schedsvc_word(PC_VIEW_CENTERS+4);
    cams[1].z=schedsvc_word(PC_VIEW_CENTERS+8);
    area.width=schedsvc_word(PC_GRID_WIDTH);
    cams[1].x=schedsvc_word(PC_VIEW_CENTERS+12);
    area.z=schedsvc_word(PC_GRID_Z);
    area.height=schedsvc_word(PC_GRID_HEIGHT);
    cams[0].size=schedsvc_word(PC_VIEW_COUNTS);
    area.x=schedsvc_word(PC_GRID_X);
    uint32_t count=schedsvc_word(ACTIVE_COUNT);
    cams[1].size=schedsvc_word(PC_VIEW_COUNTS+4);
    uint32_t node=1;
    /* Retain the caller-visible stack scratch from the two-view pass. */
    uint32_t frame=sp-88;
    MEM32(frame+24)=cams[0].size;
    MEM32(frame+28)=cams[1].size;
    MEM32(frame+36)=node;
    MEM32(frame+40)=cams[0].z;
    MEM32(frame+44)=cams[0].x;
    MEM32(frame+48)=cams[1].z;
    MEM32(frame+52)=cams[1].x;
    MEM32(frame+68)=area.z;
    MEM32(frame+72)=area.width;
    MEM32(frame+76)=area.x;
    MEM32(frame+80)=area.height;
    if ((int32_t)count>0) {
        MEM32(frame)=g_ebx;
        MEM32(frame+4)=g_ebp;
        MEM32(frame+8)=g_esi;
        MEM32(frame+12)=g_edi;
        MEM32(frame+32)=pc_grid_node(1);
        MEM32(frame+60)=count;
    }
    for (uint32_t slot=0;(int32_t)slot<(int32_t)count;++slot) {
        uint32_t actor=schedsvc_word(ACTIVE_SLOTS+4*slot);
        MEM32(frame+64)=ACTIVE_SLOTS+4*(slot+1);
        MEM32(frame+60)=count-1-slot;
        if ((int32_t)schedsvc_word(actor+PC_ACTOR_ID)<=0) continue;
        uint32_t x=schedsvc_word(actor+PC_ACTOR_BOUND_CENTER);
        uint32_t z=schedsvc_word(actor+PC_ACTOR_CENTER_Z);
        MEM32(frame+16)=x;
        MEM32(frame+20)=z;
        uint32_t radius=0;
        int visible=0,full=0;
        for (unsigned view=0;view<2;++view) {
            uint32_t kind=schedsvc_byte(actor+PC_ACTOR_CLASS);
            if (!view) radius=schedsvc_word(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
            int exact=camera_owns(actor,kind,view);
            uint32_t mask=exact?1:camera_mask(view,cams+view,x,z,radius,&exact);
            if (!view) MEM32(frame+56)=exact;
            visible|=exact;
            if (!(view?mask:(uint32_t)exact)) continue;
            if ((int32_t)cams[view].size>=FC_VIEW_LIST_LIMIT) { full=1; break; }
            uint32_t list=schedsvc_word(PC_VIEW_LISTS+4*view);
            schedsvc_store(list+4*cams[view].size,actor);
            MEM32(frame+24+4*view)=++cams[view].size;
        }
        if (!full) node=insert_contact(area,node,actor,x,z,visible,frame);
    }
    g_edx=node;
    g_eax=cams[0].size;
    g_ecx=cams[1].size;
    schedsvc_store(PC_GRID_NEXT,node);
    schedsvc_store(PC_VIEW_COUNTS,cams[0].size);
    schedsvc_store(PC_VIEW_COUNTS+4,cams[1].size);
    player_add(sp-72,72);
    g_esp=sp+4;
}

/* The thirteen specialized class routes share the same frame and a
   few handlers. Keep the originating site for callers entering mid-route. */
static inline void setup_finish(uint32_t top) {
    g_edi=MEM32(top);
    g_esi=MEM32(top+4);
    g_ebp=MEM32(top+8);
    player_add(top+12,16);
    g_esp=top+32;
}

static inline void setup_by_kind(uint32_t top,unsigned route) {
#define SETUP_TARGET(id,site,loader) [site]=loader,
    static const recomp_func_t handlers[FC_CACT_SETUP_COUNT]={
        FC_CACT_LOADERS(SETUP_TARGET)
    };
#undef SETUP_TARGET
    SCHEDSVC_INVOKE(top,0x43af79+16*route,handlers[route],g_edi);
    setup_finish(top);
}

void fc_guest_setupactor(void) {
    uint32_t top=g_esp-28;
    g_eax=fc_frame_low8(g_eax,schedsvc_byte(0x4a2910));
    MEM32(top+8)=g_ebp;
    MEM32(top+4)=g_esi;
    MEM32(top)=g_edi;
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    if ((uint8_t)g_eax) {
        schedsvc_store8(0x4a2910,0);
        schedsvc_call(0x43af36,FC_ENTRY(fc_guest_flightfieldbuild),top-4,0);
    }
    g_edi=MEM32(top+32);
    g_eax=schedsvc_word(g_edi+0x1c);
    g_ecx=schedsvc_word(g_edi+0x20);
    g_edx=schedsvc_word(g_edi);
    SCHEDSVC_INVOKE(top,0x43af4f,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74414354,g_eax);
    MEM32(top+20)=g_eax-4;
    g_ecx=schedsvc_byte(g_eax);
    g_eax=fc_cact_setup_index(g_ecx);
    player_sub(g_eax,FC_CACT_SETUP_COUNT-1);
    if (g_eax<FC_CACT_SETUP_COUNT) {
#define SETUP_ROUTE(id,site,loader) [id-FC_CACT_SETUP_FIRST]=site,
        static const uint8_t routes[FC_CACT_SETUP_COUNT]={
            FC_CACT_LOADERS(SETUP_ROUTE)
        };
#undef SETUP_ROUTE
        FC_SWITCH(0x43b0f4+4*g_eax);
        setup_by_kind(top,routes[g_eax]);
        return;
    }

    /* Ordinary classes resolve nonempty resource references in place.
       Reload the length after each resolver, including on an empty slot. */
    g_edx=schedsvc_word(g_edi+0x1c);
    g_eax=schedsvc_word(g_edi+0x20);
    g_ecx=schedsvc_word(g_edi);
    SCHEDSVC_INVOKE(top,0x43b058,FC_ENTRY(fc_guest_chunkheader),g_ecx,g_eax,0x6152534c,g_edx);
    g_ecx=g_eax+8;
    MEM32(top+16)=g_ecx;
    g_edx=(schedsvc_word(g_eax+4)-12)>>3;
    g_ebp=0;
    schedsvc_store(g_ecx,g_edx);
    g_eax=MEM32(top+16);
    if (schedsvc_word(g_eax)) {
        g_esi=8;
        do {
            g_ecx=schedsvc_word(g_eax+g_esi);
            if (g_ecx) {
                player_test(g_ecx);
                g_eax=schedsvc_word(g_eax+g_esi-4);
                SCHEDSVC_INVOKE(top,0x43b08f,FC_ENTRY(fc_guest_descriptorfind),g_eax,g_ecx);
                g_ecx=MEM32(top+16);
                schedsvc_store(g_ecx+g_esi,g_eax);
                g_eax=MEM32(top+16);
            }
            g_ecx=schedsvc_word(g_eax);
            ++g_ebp;
            g_esi+=8;
        } while (g_ebp<g_ecx);
    }
    g_eax=MEM32(top+20);
    g_edx=schedsvc_byte(g_eax+4);
    player_test(0);
    SCHEDSVC_INVOKE(top,0x43b0b6,FC_ENTRY(fc_guest_resolve_actor_method),g_edx);
    g_ecx=MEM32(top+16);
    g_edx=top+12;
    MEM32(top+12)=g_eax;
    MEM32(top-4)=g_edx;
    MEM32(top+24)=g_edi;
    schedsvc_store(g_edi,g_ecx);
    schedsvc_store(g_edi+8,0);
    schedsvc_call(0x43b0d8,FC_ENTRY(fc_guest_assignidentity),top-8,1);
    schedsvc_store(g_edi+4,g_eax);
    SCHEDSVC_INVOKE(top,0x43b0e4,FC_ENTRY(fc_guest_poolfree),g_edi);
    setup_finish(top);
}

#define ACTOR_ROUTE(n) void fc_guest_resume_setupactor_##n(void) { setup_by_kind(g_esp,n); }
ACTOR_ROUTE(0)
ACTOR_ROUTE(1)
ACTOR_ROUTE(2)
ACTOR_ROUTE(3)
ACTOR_ROUTE(4)
ACTOR_ROUTE(5)
ACTOR_ROUTE(6)
ACTOR_ROUTE(7)
ACTOR_ROUTE(8)
ACTOR_ROUTE(9)
ACTOR_ROUTE(10)
ACTOR_ROUTE(11)
ACTOR_ROUTE(12)
#undef ACTOR_ROUTE
