/* Actor method boundaries. Resume points retain the caller's live
   registers and the outstanding portion of its argument packet. */
#include "native_actorsvc.h"
#include "native_moving_platform.h"
#include "rewrite_moving_platform_layout.h"
#include "math/native_integer.h"
#include "actor_callbacks.h"
#include "actor_dispatch_rules.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/scripts/native_commands.h"
#include "rewrite_actor_layout.h"
#include "rewrite_actorsvc_frame.h"
#include "core/play_session.h"

#ifndef FC_CLASSIFIER
#define FC_CLASSIFIER(address) ((void)0)
#endif

enum {
    SVC_DEFAULT_TRANSFORM=0x48c158,
    SVC_PLAYERS=0x511fd0
};

static inline void svc_return_pair(uint32_t sp) {
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_actordraw(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    g_edi=g_esi+0x28;
    g_eax=actorsvc_word(g_edi);
    if (!g_eax) {
        player_test(g_eax=0);
        svc_return_pair(sp);
        return;
    }
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+0x92));
    if (!(uint8_t)g_eax) g_ecx=fc_frame_low8(g_ecx,actorsvc_byte(g_esi+0x93));
    if ((uint8_t)g_eax || (uint8_t)g_ecx) {
        fc_frame_test32(g_eax,255);
        g_eax&=255;
        g_ecx=actorsvc_byte(g_esi+0x93);
        ACTORSVC_INVOKE(f,0x41a3c3,FC_ENTRY(fc_guest_uvpair),g_eax,g_ecx);
    }
    g_edx=MEM32(sp+8);
    g_eax=g_esi+0x24;
    fc_frame_test32(g_edx,255);
    g_edx&=255;
    ACTORSVC_INVOKE(f,0x41a3db,FC_ENTRY(fc_guest_admitmodel),g_edi,g_eax,g_edx);
    /* Reuse the low byte of the first argument across the tint reset. */
    MEM8(sp+4)=(uint8_t)g_eax;
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+0x92));
    if (!(uint8_t)g_eax) g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+0x93));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        ACTORSVC_INVOKE(f,0x41a3ff,FC_ENTRY(fc_guest_uvpair),0,0);
    }
    uint32_t result=MEM32(sp+4);
    fc_frame_test32(result,255);
    g_eax=result&255;
    svc_return_pair(sp);
}

enum SvcCommon {
    COMMON_SIZE,COMMON_INIT,COMMON_DRAW,COMMON_END,COMMON_EMPTY,
    COMMON_PACKET,COMMON_CONTACT,COMMON_QUERY,COMMON_ACCEPT,COMMON_HEADING
};

static void svc_common(enum SvcCommon method) {
    uint32_t sp=g_esp;
    switch (method) {
    case COMMON_SIZE: g_eax=0xa0; break;
    case COMMON_INIT:
        g_eax=MEM32(sp+12);
        g_ecx=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x41a447,FC_ENTRY(fc_guest_actorinit),g_ecx,g_eax);
        player_test(g_eax=0);
        break;
    case COMMON_DRAW: {
        g_eax=MEM32(sp+8);
        uint32_t flags=actorsvc_byte(g_eax+0x24);
        if (flags&0x20) player_test(g_eax=0);
        else {
            fc_frame_test8(flags,0x20);
            ACTORSVC_INVOKE(sp,0x41a45f,FC_ENTRY(fc_guest_actordraw),g_eax,1);
        }
        break;
    }
    case COMMON_END:
        g_edx=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x41a471,FC_ENTRY(fc_guest_actorend),g_edx,1,1);
        break;
    case COMMON_EMPTY: player_test(g_eax=0); break;
    case COMMON_PACKET:
        g_eax=MEM32(sp+12);
        g_ecx=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x41a487,FC_ENTRY(fc_guest_packethit),g_ecx,g_eax);
        break;
    case COMMON_CONTACT:
        g_edx=MEM32(sp+12);
        g_eax=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x41a49b,FC_ENTRY(fc_guest_contacthit),g_ecx,g_eax,g_edx);
        break;
    case COMMON_QUERY:
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x41a4ae,FC_ENTRY(fc_guest_actorquery),g_edx,g_ecx);
        break;
    case COMMON_ACCEPT: g_eax=1; break;
    case COMMON_HEADING:
        g_eax=MEM32(sp+8);
        g_ecx=actorsvc_word(g_eax+0x78);
        g_edx=actorsvc_word(g_eax+0x80);
        ACTORSVC_INVOKE(sp,0x41a4cc,FC_ENTRY(fc_guest_heading),g_edx,g_ecx);
        g_eax=fc_asr32(g_eax,12);
        fc_frame_test32(g_eax,4095);
        g_eax&=4095;
        break;
    }
    g_esp=sp+4;
}

void fc_guest_common_actor_method(void) {
    static const enum SvcCommon methods[]={
        COMMON_SIZE,COMMON_INIT,COMMON_DRAW,COMMON_END,
        COMMON_EMPTY,COMMON_EMPTY,COMMON_EMPTY,COMMON_EMPTY,
        COMMON_PACKET,COMMON_ACCEPT,COMMON_CONTACT,COMMON_QUERY,
        COMMON_EMPTY,COMMON_CONTACT,COMMON_HEADING,COMMON_ACCEPT
    };
    g_ecx=MEM32(g_esp+4);
    g_eax=g_ecx-1;
    if (g_eax>15) {
        player_test(g_eax=UINT32_MAX);
        g_esp+=4;
        return;
    }
    player_sub(g_eax,15);
    FC_SWITCH(0x41a4e4+4*g_eax);
    svc_common(methods[g_eax]);
}

void fc_guest_resume_common_actor_method_0(void) { svc_common(COMMON_SIZE); }
void fc_guest_resume_common_actor_method_1(void) { svc_common(COMMON_INIT); }
void fc_guest_resume_common_actor_method_2(void) { svc_common(COMMON_DRAW); }
void fc_guest_resume_common_actor_method_3(void) { svc_common(COMMON_END); }
void fc_guest_resume_common_actor_method_4(void) { svc_common(COMMON_EMPTY); }
void fc_guest_resume_common_actor_method_5(void) { svc_common(COMMON_PACKET); }
void fc_guest_resume_common_actor_method_6(void) { svc_common(COMMON_CONTACT); }
void fc_guest_resume_common_actor_method_7(void) { svc_common(COMMON_QUERY); }
void fc_guest_resume_common_actor_method_8(void) { svc_common(COMMON_ACCEPT); }
void fc_guest_resume_common_actor_method_9(void) { svc_common(COMMON_HEADING); }

static void svc_bind_descriptor(uint32_t actor,uint32_t descriptor,uint32_t hooks) {
    if (hooks) {
        for (unsigned i=0;i<3;i++)
            actorsvc_store(actor+PC_ACTOR_HIT_SCRIPT+4*i,actorsvc_word(hooks+0x24+4*i));
    } else {
        /* An absent table clears retirement first, then hit and event. */
        actorsvc_store(actor+PC_ACTOR_RETIRE_SCRIPT,0);
        actorsvc_store(actor+PC_ACTOR_HIT_SCRIPT,0);
        actorsvc_store(actor+PC_ACTOR_EVENT_SCRIPT,0);
    }
    actorsvc_store8(actor+0x92,actorsvc_byte(descriptor+0x22));
    actorsvc_store8(actor+0x93,actorsvc_byte(descriptor+0x23));
    actorsvc_store8(actor+0x18,actorsvc_byte(descriptor+0x1c));
    actorsvc_store16(actor+PC_ACTOR_NUMBER,actorsvc_half(descriptor));
    actorsvc_store8(actor+0x17,actorsvc_byte(descriptor+0x1d));
    actorsvc_store8(actor+PC_ACTOR_CLASS,actorsvc_byte(descriptor+4));
    uint32_t level=actorsvc_byte(descriptor+0x1f);
    actorsvc_store8(actor+PC_ACTOR_DAMAGE_KIND,level<15?level:15);
    actorsvc_store8(actor+PC_ACTOR_BANDS,actorsvc_byte(descriptor+0x20));
    actorsvc_store8(actor+PC_ACTOR_CHANNEL,actorsvc_byte(descriptor+0x21));
    actorsvc_store8(actor+PC_ACTOR_CHANNEL_HANDLE,255);
    actorsvc_store16(actor+PC_ACTOR_HEALTH,actorsvc_half(descriptor+0x18));
    actorsvc_store16(actor+PC_ACTOR_CONTACT_DAMAGE,actorsvc_half(descriptor+0x1a));
    actorsvc_store8(actor+0x23,actorsvc_byte(descriptor+0x1e));
    uint32_t flags=actorsvc_word(descriptor+0x14);
    uint32_t health=actorsvc_half(actor+PC_ACTOR_HEALTH);
    g_edi=flags&~(uint32_t)FC_ACTOR_CHANNEL_ACTIVE;
    actorsvc_store16(actor+PC_ACTOR_MAX_HEALTH,health);
    actorsvc_store(actor+PC_ACTOR_FLAGS,flags);
    actorsvc_store(actor+PC_ACTOR_FLAGS,g_edi);
    /* A protected descriptor can start with the one-shot end guard
       already set, even though no death has occurred. */
    if (g_edi&FC_ACTOR_REJECT_HITS)
        actorsvc_store(actor+PC_ACTOR_FLAGS,g_edi|FC_ACTOR_END_GUARD);
}

void fc_guest_actorinit(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebp=MEM32(sp+4);
    for (unsigned slot=0;slot<4;slot++) actorsvc_store8(g_ebp+12+slot*2,0);
    uint32_t packet=MEM32(sp+8);
    uint32_t hooks=actorsvc_word(packet+12);
    g_ebx=actorsvc_word(packet+8);
    svc_bind_descriptor(g_ebp,g_ebx,hooks);
    g_esi=actorsvc_word(packet+4);
    if (g_esi) {
        g_eax=actorsvc_word(g_esi+8);
        player_sub(g_eax,0);
        uint32_t model=g_eax?actorsvc_word(g_eax):0;
        g_ecx=actorsvc_word(g_ebp+0x24);
        g_edx=g_ebp+0x28;
        ACTORSVC_INVOKE(f,0x41a634,FC_ENTRY(fc_guest_framepose),g_edx,model,g_ecx);
        uint32_t ref=actorsvc_word(g_esi+0x10);
        actorsvc_store(g_ebp+PC_ACTOR_REMAINS,ref?actorsvc_word(ref):0);
    } else {
        /* The nine words are read and written in pairs, including for
           descriptors or transforms supplied on the parent's stack. */
        for (unsigned i=0;i<9;i++)
            actorsvc_store(g_ebp+0x2c+4*i,actorsvc_word(SVC_DEFAULT_TRANSFORM+4*i));
        g_edi=g_ebp+0x50;
        actorsvc_store(g_ebp+PC_ACTOR_REMAINS,0);
        actorsvc_store(g_ebp+0x28,0);
        actorsvc_store(g_ebp+0x68,0);
        actorsvc_store16(g_ebp+0x6c,0);
        actorsvc_store16(g_ebp+0x6e,0);
        actorsvc_store8(g_ebp+0x72,0);
    }
    g_edx=0;
    player_add(g_ebx,8);
    g_ebx+=8;
    MEM32(f-4)=g_ebp;
    for (unsigned i=0;i<3;i++) {
        uint32_t component=actorsvc_word(g_ebx+4*i);
        actorsvc_store(g_ebp+0x50+4*i,component);
        if (i==1) g_esi=component;
    }
    g_eax=g_ebp+0x5c;
    actorsvc_store(g_eax,actorsvc_word(g_ebx));
    actorsvc_store(g_eax+4,actorsvc_word(g_ebx+4));
    g_ecx=actorsvc_word(g_ebx+8);
    actorsvc_store(g_ebp+0x78,0);
    actorsvc_store(g_ebp+0x7c,0);
    actorsvc_store(g_eax+8,g_ecx);
    actorsvc_store(g_ebp+0x80,0);
    actorsvc_store(g_ebp+0x84,0);
    actorsvc_store(g_ebp+0x88,0);
    actorsvc_store16(g_ebp+0x90,0x7f00);
    actorsvc_store(g_ebp+PC_ACTOR_KILLER,UINT32_MAX);
    actorsvc_call(0x41a6d1,FC_ENTRY(fc_guest_aggregatequeue),f-8,1);
    fc_frame_return(sp);
}

enum SvcQuery {
    QUERY_HEALTH,QUERY_X,QUERY_Y,QUERY_Z,QUERY_ANGLE,QUERY_GAP,
    QUERY_CLASS,QUERY_GROUP,QUERY_ZERO
};

static void svc_query(uint32_t f,enum SvcQuery field) {
    switch (field) {
    case QUERY_HEALTH: g_eax=actorsvc_i16(MEM32(f+20)+0x1c); break;
    case QUERY_X:
        g_ecx=MEM32(f+20);
        g_eax=actorsvc_word(g_ecx+0x50);
        break;
    case QUERY_Y:
        g_edx=MEM32(f+20);
        g_eax=actorsvc_word(g_edx+0x54);
        break;
    case QUERY_Z: g_eax=actorsvc_word(MEM32(f+20)+0x58); break;
    case QUERY_ANGLE:
        g_ecx=MEM32(f+20);
        g_eax=actorsvc_word(g_ecx+0x84);
        break;
    case QUERY_GAP:
        /* Both player slots participate even in a single-player game. */
        g_ebx=MEM32(f+20);
        g_edi=INT32_MAX;
        g_ebp=g_ebx+0x5c;
        for (g_esi=SVC_PLAYERS;g_esi<SVC_PLAYERS+8;g_esi+=4) {
            uint32_t player=actorsvc_word(g_esi);
            g_edx=player+0x5c;
            player_add(player,0x5c);
            ACTORSVC_INVOKE(f,0x41a8d0,FC_ENTRY(fc_guest_separation),g_ebp,g_edx);
            g_ecx=actorsvc_word(g_esi);
            g_edx=actorsvc_word(g_ecx+0x68);
            g_ecx=actorsvc_word(g_ebx+0x68);
            g_edx+=g_ecx;
            g_eax-=g_edx;
            if ((int32_t)g_eax<(int32_t)g_edi) g_edi=g_eax;
        }
        g_ecx=(int32_t)g_edi<0?g_edi:0;
        player_sub(g_edi,g_ecx);
        g_eax=g_edi-g_ecx;
        break;
    case QUERY_CLASS:
        g_edx=MEM32(f+20);
        player_test(0);
        g_eax=actorsvc_byte(g_edx+0x17);
        break;
    case QUERY_GROUP:
        g_ecx=MEM32(f+20);
        player_test(0);
        g_eax=actorsvc_byte(g_ecx+0x18);
        break;
    case QUERY_ZERO: player_test(g_eax=0); break;
    }
    fc_frame_return(f+16);
}

void fc_guest_actorquery(void) {
    static const enum SvcQuery fields[]={
        QUERY_HEALTH,QUERY_X,QUERY_Y,QUERY_Z,QUERY_ANGLE,QUERY_GAP,QUERY_ZERO,QUERY_CLASS,QUERY_GROUP
    };
    g_eax=MEM32(g_esp+8);
    fc_frame_save(g_esp);
    player_sub(g_eax,8);
    if (g_eax<=8) FC_SWITCH(0x41a928+4*g_eax);
    svc_query(g_esp-16,g_eax<=8?fields[g_eax]:QUERY_ZERO);
}

void fc_guest_resume_actorquery_0(void) { svc_query(g_esp,QUERY_HEALTH); }
void fc_guest_resume_actorquery_1(void) { svc_query(g_esp,QUERY_X); }
void fc_guest_resume_actorquery_2(void) { svc_query(g_esp,QUERY_Y); }
void fc_guest_resume_actorquery_3(void) { svc_query(g_esp,QUERY_Z); }
void fc_guest_resume_actorquery_4(void) { svc_query(g_esp,QUERY_ANGLE); }
void fc_guest_resume_actorquery_5(void) { svc_query(g_esp,QUERY_GAP); }
void fc_guest_resume_actorquery_6(void) { svc_query(g_esp,QUERY_CLASS); }
void fc_guest_resume_actorquery_7(void) { svc_query(g_esp,QUERY_GROUP); }
void fc_guest_resume_actorquery_8(void) { svc_query(g_esp,QUERY_ZERO); }

/* The optional PA test assist suppresses only the subtraction. Keep the
   original flags, stores, health refresh, and scripted notifications. */
#if defined(FC_DESKTOP_PLAYER)
#include "ui/developer.h"
#endif
static inline uint32_t svc_after_damage(uint32_t actor,uint32_t current,uint32_t amount) {
#if defined(FC_DESKTOP_PLAYER)
    if (fc_dev_block_tank(actor)) return current;
#else
    (void)actor;
#endif
    return current-amount;
}

static void svc_hit_script(uint32_t f,uint32_t site) {
    uint32_t health=actorsvc_half(g_esi+PC_ACTOR_HEALTH);
    fc_frame_cmp16(health,0);
    g_edx=(int16_t)health<0;
    ACTORSVC_INVOKE(f,site,FC_ENTRY(fc_guest_mission_expression),g_eax,g_edx,g_ecx,g_esi);
}

void fc_guest_packethit(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+8);
    MEM32(sp-8)=g_esi;
    MEM32(f)=g_edi;
    /* Packet damage is an unsigned halfword, unlike the two contact paths. */
    g_edi=actorsvc_half(g_ebx+PC_PACKET_DAMAGE);
    player_test(g_edi);
    if (fc_hit_positive(FC_HIT_PACKET,(uint16_t)g_edi)) {
        g_esi=MEM32(sp+4);
        uint32_t previous=actorsvc_half(g_esi+PC_ACTOR_HEALTH);
        g_ecx=(uint32_t)(int16_t)previous;
        g_eax=svc_after_damage(g_esi,fc_frame_low16(g_eax,previous),g_edi);
        actorsvc_store16(g_esi+PC_ACTOR_HEALTH,g_eax);
        if ((int16_t)g_eax<0) {
            g_eax=actorsvc_word(g_ebx+PC_PACKET_SOURCE);
            if (g_eax) actorsvc_store(g_esi+PC_ACTOR_KILLER,actorsvc_word(g_eax+PC_ACTOR_ID));
        } else {
            g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+PC_ACTOR_BANDS));
            if ((uint8_t)g_eax) {
                uint32_t flags=actorsvc_word(g_esi+PC_ACTOR_FLAGS);
                if (!(flags&FC_ACTOR_SKIP_BANDS)) {
                    fc_frame_test32(flags,FC_ACTOR_SKIP_BANDS);
                    ACTORSVC_INVOKE(f,0x41a72b,FC_ENTRY(fc_guest_healthrefresh),g_esi,g_ecx);
                }
            }
        }
        g_edx=actorsvc_word(g_esi+PC_ACTOR_FLAGS)|FC_ACTOR_HIT;
        g_eax=actorsvc_word(g_esi+PC_ACTOR_HIT_SCRIPT);
        player_test(g_eax);
        actorsvc_store(g_esi+PC_ACTOR_FLAGS,g_edx);
        if (g_eax) {
            g_ecx=actorsvc_word(g_ebx)&0x7fff;
            svc_hit_script(f,0x41a75e);
        }
    }
    g_eax=g_edi;
    g_edi=MEM32(f);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void svc_apply_contact(uint32_t f) {
    uint32_t previous=actorsvc_half(g_esi+PC_ACTOR_HEALTH);
    g_ecx|=FC_ACTOR_HIT;
    g_ebx=(uint32_t)(int16_t)previous;
    g_eax=svc_after_damage(g_esi,fc_frame_low16(g_eax,previous),g_edx);
    actorsvc_store(g_esi+PC_ACTOR_FLAGS,g_ecx);
    actorsvc_store16(g_esi+PC_ACTOR_HEALTH,g_eax);
    if (g_ebp==FC_HIT_IMPACT) {
        g_edx=actorsvc_byte(g_edi+PC_IMPACT_KIND);
        FcHitEffect effect=fc_hit_effect((uint8_t)g_edx);
        if (effect.update_kind) {
            g_edx=effect.mark;
            actorsvc_store8(g_esi+PC_ACTOR_DAMAGE_KIND,actorsvc_byte(g_esi+PC_ACTOR_DAMAGE_KIND)|g_edx);
        }
    } else actorsvc_store8(g_esi+PC_ACTOR_DAMAGE_KIND,actorsvc_byte(g_esi+PC_ACTOR_DAMAGE_KIND)&15);
    if ((int16_t)g_eax<0) {
        if (g_ebp==FC_HIT_IMPACT) {
            g_edi=actorsvc_word(g_edi+PC_PACKET_SOURCE);
            if (g_edi) {
                g_ecx=actorsvc_word(g_edi+PC_ACTOR_ID)|FC_IMPACT_ID_TAG;
                actorsvc_store(g_esi+PC_ACTOR_KILLER,g_ecx);
            }
        } else {
            g_edx=actorsvc_word(g_edi+PC_ACTOR_ID);
            actorsvc_store(g_esi+PC_ACTOR_KILLER,g_edx);
        }
    } else {
        g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+PC_ACTOR_BANDS));
        if ((uint8_t)g_eax && !(g_ecx&FC_ACTOR_SKIP_BANDS)) {
            fc_frame_test32(g_ecx,FC_ACTOR_SKIP_BANDS);
            ACTORSVC_INVOKE(f,0x41a82d,FC_ENTRY(fc_guest_healthrefresh),g_esi,g_ebx);
        }
    }
    g_eax=actorsvc_word(g_esi+PC_ACTOR_HIT_SCRIPT);
    if (g_eax) {
        g_ecx=MEM32(f+28);
        svc_hit_script(f,0x41a850);
    }
}

void fc_guest_contacthit(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_esi=MEM32(sp+8);
    g_ecx=actorsvc_word(g_esi+PC_ACTOR_FLAGS);
    if (!(g_ecx&FC_ACTOR_REJECT_HITS)) {
        g_ebp=MEM32(sp+4);
        g_edi=MEM32(sp+12);
        if (g_ebp==FC_HIT_IMPACT) {
            g_edx=actorsvc_i16(g_edi+PC_IMPACT_AMOUNT);
            g_eax=actorsvc_word(g_edi);
        } else {
            g_edx=actorsvc_i16(g_edi+PC_ACTOR_CONTACT_DAMAGE);
            g_eax=actorsvc_half(g_edi+PC_ACTOR_NUMBER);
        }
        MEM32(sp+12)=g_eax;
        g_ebx=g_eax&0x7fff;
        MEM32(sp+12)=g_ebx;
        if (fc_hit_positive(FC_HIT_CONTACT,(uint16_t)g_edx)) svc_apply_contact(sp-16);
    }
    player_test(g_eax=0);
    fc_frame_return(sp);
}

enum SvcPlatform { PLATFORM_SIZE,PLATFORM_INIT,PLATFORM_TICK,PLATFORM_FREE,PLATFORM_COMMON };

static void svc_platform(uint32_t f,enum SvcPlatform method) {
    switch (method) {
    case PLATFORM_SIZE: g_eax=PC_PLATFORM_BYTES; break;
    case PLATFORM_INIT:
    case PLATFORM_TICK:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        if (method==PLATFORM_INIT) {
            ACTORSVC_INVOKE(f,0x41dd30,FC_ENTRY(fc_guest_platforminit),g_edx,g_ecx,g_eax);
        } else {
            ACTORSVC_INVOKE(f,0x41dd4a,FC_ENTRY(fc_guest_platformmotion),g_edx,g_ecx,g_eax);
            player_test(g_eax=0);
        }
        break;
    case PLATFORM_FREE:
    case PLATFORM_COMMON:
        if (method==PLATFORM_FREE) {
            uint32_t flags=actorsvc_byte(g_edi+PC_PLATFORM_FLAGS);
            fc_frame_test8(flags,FC_PLATFORM_FLOOR);
            if (flags&FC_PLATFORM_FLOOR) ACTORSVC_INVOKE(f,0x41dd61,FC_ENTRY(fc_guest_floorunlink),g_edi);
        }
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        ACTORSVC_INVOKE(f,0x41dd75,FC_ENTRY(fc_guest_common_actor_method),g_esi,g_edi,g_ecx,g_eax);
        break;
    }
    svc_return_pair(f+8);
}

void fc_guest_moving_platform_method(void) {
    static const enum SvcPlatform methods[]={
        PLATFORM_SIZE,PLATFORM_INIT,PLATFORM_COMMON,PLATFORM_COMMON,PLATFORM_FREE,PLATFORM_TICK
    };
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+8);
    g_eax=g_esi-1;
    player_sub(g_eax,5);
    if (g_eax<=5) FC_SWITCH(0x41dd80+4*g_eax);
    svc_platform(sp-8,g_eax<=5?methods[g_eax]:PLATFORM_COMMON);
}

void fc_guest_resume_moving_platform_method_0(void) { svc_platform(g_esp,PLATFORM_SIZE); }
void fc_guest_resume_moving_platform_method_1(void) { svc_platform(g_esp,PLATFORM_INIT); }
void fc_guest_resume_moving_platform_method_2(void) { svc_platform(g_esp,PLATFORM_TICK); }
void fc_guest_resume_moving_platform_method_3(void) { svc_platform(g_esp,PLATFORM_FREE); }
void fc_guest_resume_moving_platform_method_4(void) { svc_platform(g_esp,PLATFORM_COMMON); }

#include "gameplay/weapons/native_projectile.h"
#include "gameplay/combat/rewrite_impact_layout.h"

enum SvcShot {
    SHOT_SIZE,SHOT_INIT,SHOT_TICK,SHOT_FILTER,SHOT_CONTACT,
    SHOT_PACKET,SHOT_EMPTY,SHOT_AREA,SHOT_EMIT,SHOT_COMMON
};

enum { PC_SHOT_PART_OWNER=236, PC_SHOT_TRIGGER_FLAGS=160 };
static uint8_t svc_shot_class(uint32_t actor) { return actorsvc_byte(actor+PC_ACTOR_CLASS); }
static uint8_t svc_shot_team(uint32_t actor) { return actorsvc_byte(actor+PC_ACTOR_TEAM); }
static uint16_t svc_shot_number(uint32_t actor) { return actorsvc_half(actor+PC_ACTOR_NUMBER); }
static uint32_t svc_proxy_owner(uint32_t proxy) { return actorsvc_word(proxy+PC_PROXY_OWNER); }
static uint32_t svc_part_owner(uint32_t part) { return actorsvc_word(part+PC_SHOT_PART_OWNER); }

static void svc_shot_filter(void) {
    static const FcShotActors actors={
        svc_shot_class,svc_shot_team,svc_shot_number,svc_proxy_owner,svc_part_owner
    };
    uint32_t shot=MEM32(g_ebp+12);
    g_ecx=MEM32(g_ebp+16);
    uint32_t source=actorsvc_word(shot+PC_FLIGHT_SOURCE);
    FcShotFilter result=fc_shot_filter(&actors,shot,source,g_ecx);
    /* Early rejections leave a partial value in DX. Only the final
       comparison publishes a full boolean and the comparison flags. */
    switch (result.decision) {
    case FC_SHOT_PARENT:
    case FC_SHOT_SAME_TEAM:
        g_edx=fc_frame_low8(g_edx,result.detail);
        break;
    case FC_SHOT_SAME_NUMBER:
        g_edx=fc_frame_low16(g_edx,result.detail);
        break;
    case FC_SHOT_SOURCE:
    case FC_SHOT_ACCEPT:
        player_sub(source,g_ecx);
        g_eax=g_edx=result.decision==FC_SHOT_ACCEPT;
        return;
    }
    player_test(g_eax=0);
}

static void svc_shot_contact(void) {
    g_ecx=MEM32(g_ebp+16);
    if (svc_shot_class(g_ecx)==FC_CLASS_CONTACT_TRIGGER &&
        (actorsvc_byte(g_ecx+PC_SHOT_TRIGGER_FLAGS)&FC_SHOT_TRIGGER_PASS)) return;
    g_edx=MEM32(g_ebp+12);
    if (actorsvc_byte(g_edx+PC_FLIGHT_SUBTYPE)!=FC_PROJECTILE_FIELD) {
        actorsvc_store16(g_edx+PC_ACTOR_HEALTH,UINT16_MAX);
        return;
    }
    int16_t health=(int16_t)actorsvc_half(g_ecx+PC_ACTOR_HEALTH);
    int16_t strength=(int16_t)actorsvc_half(g_ecx+PC_ACTOR_CONTACT_DAMAGE);
    actorsvc_store(g_edx+PC_FLIGHT_MODE,FC_GUIDANCE_REACQUIRE);
    g_ecx=0u-fc_contact_cost(health,strength);
    uint32_t remaining=actorsvc_half(g_edx+PC_ACTOR_HEALTH)+g_ecx;
    actorsvc_store16(g_edx+PC_ACTOR_HEALTH,remaining);
}

static void svc_shot_packet(uint32_t f) {
    g_eax=MEM32(g_ebp+16);
    g_esi=actorsvc_word(g_eax+PC_PACKET_SOURCE);
    if (!g_esi) return;
    uint32_t flags=actorsvc_byte(g_eax+PC_SHOT_PACKET_FLAGS);
    fc_frame_test8(flags,FC_SHOT_PACKET_CHECK_TEAM);
    g_ecx=MEM32(g_ebp+12);
    if (flags&FC_SHOT_PACKET_CHECK_TEAM) {
        uint8_t source=svc_shot_team(g_esi);
        g_edx=fc_frame_low8(g_edx,source);
        uint8_t receiver=svc_shot_team(g_ecx);
        if (source==receiver) return;
        fc_frame_cmp8(source,receiver);
    }
    g_edx=MEM32(g_ebp+20);
    ACTORSVC_INVOKE(f,0x422e51,FC_ENTRY(fc_guest_common_actor_method),g_ebx,g_ecx,g_eax,g_edx);
}

/* Scale the area strength by distance from the stored launch point.
   Each square rounds independently before the 32-bit sum. */
static void svc_shot_distance(uint32_t f) {
    uint32_t x=fc_shot_world((int16_t)actorsvc_half(g_esi+PC_FLIGHT_SPAWN_X));
    x-=actorsvc_word(g_esi+PC_ACTOR_X);
    uint32_t y=fc_shot_world((int16_t)actorsvc_half(g_esi+PC_FLIGHT_SPAWN_Y));
    uint32_t z=fc_shot_world((int16_t)actorsvc_half(g_esi+PC_FLIGHT_SPAWN_Z));
    g_edi=actorsvc_word(g_esi+PC_ACTOR_Z);
    MEM32(g_ebp-12)=x;
    y-=actorsvc_word(g_esi+PC_ACTOR_Y);
    z-=g_edi;
    MEM32(g_ebp-8)=y;
    MEM32(g_ebp-4)=z;
    FcShotTerms terms=fc_shot_terms(x,y,z);
    g_ecx=terms.x;
    g_ebx=terms.y;
    g_edx=terms.z&0xffff0000u;
    g_edi=fc_frame_low16(g_edi,actorsvc_half(g_esi+PC_ACTOR_CONTACT_DAMAGE));
    player_add(terms.z+terms.y,terms.x);
    g_eax=terms.z+terms.y+terms.x;
    ACTORSVC_INVOKE(f,0x422ef0,FC_ENTRY(fc_guest_sqrt_q16),g_eax);
    /* Strength was saved before the distance call. Range is live afterwards.
       Subtract in the full word, retaining the high half from position Z. */
    g_ecx=actorsvc_i16(g_esi+PC_FLIGHT_RANGE);
    g_ebx=MEM32(g_ebp+8);
    FcShotFalloff falloff=fc_shot_falloff((int16_t)g_edi,g_eax,(int16_t)g_ecx);
    g_eax=falloff.loss;
    g_edx=falloff.remainder;
    g_edi-=falloff.loss;
}

static void svc_shot_area(uint32_t f,enum SvcShot method) {
    if (method==SHOT_AREA) {
        uint32_t radius=actorsvc_half(g_esi+PC_FLIGHT_BLAST);
        fc_frame_cmp16(radius,0);
        if ((int16_t)radius<=0) return;
        if (actorsvc_byte(g_esi+PC_FLIGHT_OPTIONS)&FC_SHOT_FALLOFF) svc_shot_distance(f);
        else g_edi=fc_frame_low16(g_edi,actorsvc_half(g_esi+PC_ACTOR_CONTACT_DAMAGE));
    }
    fc_frame_test16(g_edi,g_edi);
    if ((int16_t)g_edi<=0) return;
    uint32_t radius=actorsvc_i16(g_esi+PC_FLIGHT_BLAST);
    uint32_t owner=actorsvc_word(g_esi+PC_FLIGHT_SOURCE);
    g_ecx=(uint32_t)(int16_t)g_edi;
    g_eax=fc_shot_world((int16_t)radius);
    player_shift(g_eax,(radius>>24)&1);
    g_edx=g_esi+PC_ACTOR_X;
    ACTORSVC_INVOKE(f,0x422f36,FC_ENTRY(fc_guest_effectarea),g_edx,g_ecx,g_eax,owner);
}

static void svc_shot(uint32_t f,enum SvcShot method) {
    switch (method) {
    case SHOT_SIZE: g_eax=PC_FLIGHT_BYTES; break;
    case SHOT_INIT:
        g_eax=MEM32(g_ebp+20);
        g_ecx=MEM32(g_ebp+16);
        g_edx=MEM32(g_ebp+12);
        ACTORSVC_INVOKE(f,0x422d1a,FC_ENTRY(fc_guest_shotsetup),g_edx,g_ecx,g_eax);
        player_test(g_eax=0);
        break;
    case SHOT_TICK:
        g_eax=MEM32(g_ebp+16);
        g_ecx=MEM32(g_ebp+12);
        ACTORSVC_INVOKE(f,0x422d33,FC_ENTRY(fc_guest_missilestep),g_ecx,g_eax);
        player_test(g_eax=0);
        break;
    case SHOT_FILTER: svc_shot_filter(); break;
    case SHOT_CONTACT:
        svc_shot_contact();
        player_test(g_eax=0);
        break;
    case SHOT_PACKET:
    case SHOT_EMPTY:
        if (method==SHOT_PACKET) svc_shot_packet(f);
        player_test(g_eax=0);
        break;
    case SHOT_AREA:
    case SHOT_EMIT:
    case SHOT_COMMON:
        if (method!=SHOT_COMMON) svc_shot_area(f,method);
        g_eax=MEM32(g_ebp+20);
        g_ecx=MEM32(g_ebp+16);
        ACTORSVC_INVOKE(f,0x422f48,FC_ENTRY(fc_guest_common_actor_method),g_ebx,g_esi,g_ecx,g_eax);
        break;
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=g_ebp+8;
    g_ebp=MEM32(g_ebp);
}

void fc_guest_shot_method(void) {
    static const enum SvcShot methods[]={
        SHOT_SIZE,SHOT_INIT,SHOT_COMMON,SHOT_AREA,SHOT_EMPTY,SHOT_TICK,
        SHOT_COMMON,SHOT_COMMON,SHOT_PACKET,SHOT_FILTER,SHOT_CONTACT
    };
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-20)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(sp-24)=g_esi;
    g_esi=MEM32(sp+8);
    MEM32(sp-28)=g_edi;
    g_eax=g_ebx-1;
    player_sub(g_eax,10);
    if (g_eax<=10) FC_SWITCH(0x422f58+4*g_eax);
    svc_shot(sp-28,g_eax<=10?methods[g_eax]:SHOT_COMMON);
}

void fc_guest_resume_shot_method_0(void) { svc_shot(g_esp,SHOT_SIZE); }
void fc_guest_resume_shot_method_1(void) { svc_shot(g_esp,SHOT_INIT); }
void fc_guest_resume_shot_method_2(void) { svc_shot(g_esp,SHOT_TICK); }
void fc_guest_resume_shot_method_3(void) { svc_shot(g_esp,SHOT_FILTER); }
void fc_guest_resume_shot_method_4(void) { svc_shot(g_esp,SHOT_CONTACT); }
void fc_guest_resume_shot_method_5(void) { svc_shot(g_esp,SHOT_PACKET); }
void fc_guest_resume_shot_method_6(void) { svc_shot(g_esp,SHOT_EMPTY); }
void fc_guest_resume_shot_method_7(void) { svc_shot(g_esp,SHOT_AREA); }
void fc_guest_resume_shot_method_8(void) { svc_shot(g_esp,SHOT_EMIT); }
void fc_guest_resume_shot_method_9(void) { svc_shot(g_esp,SHOT_COMMON); }

#include "rewrite_animated_layout.h"

#include "gameplay/ai/native_route_policy.h"

enum SvcCycle {
    CYCLE_SIZE,CYCLE_INIT,CYCLE_DAMAGE,CYCLE_CONTACT,CYCLE_AFTER_HIT,
    CYCLE_TERMINAL,CYCLE_EVENT,CYCLE_TICK,CYCLE_FILTER,CYCLE_READ,
    CYCLE_NEXT,CYCLE_RESTORE,CYCLE_QUERY,CYCLE_DRAW,CYCLE_RELEASE,
    CYCLE_COMMON,CYCLE_COLOR,CYCLE_HEADING
};

static int svc_animated_class(uint32_t actor) {
    uint32_t type=actorsvc_byte(actor+PC_ACTOR_CLASS);
    fc_frame_cmp8(type,FC_CLASS_ANIMATED);
    return type==FC_CLASS_ANIMATED;
}

static int svc_terminal_active(void) {
    if (!svc_animated_class(g_esi)) return 0;
    uint32_t state=actorsvc_byte(g_esi+PC_TERMINAL_STATE);
    fc_frame_cmp8(state,FC_TERMINAL_PLAYING);
    return state==FC_TERMINAL_PLAYING;
}

static int svc_cycle_model(void) {
    if (!svc_animated_class(g_esi)) return 0;
    g_ecx=actorsvc_word(g_esi+PC_ACTOR_MODEL);
    g_eax=actorsvc_word(g_ecx+PC_ANIMATED_MODEL_CLIPS);
    player_test(g_eax);
    return g_eax!=0;
}

static void svc_cycle_hit(uint32_t f,enum SvcCycle method) {
    if (method!=CYCLE_AFTER_HIT) {
        g_esi=MEM32(f+24);
        if (svc_terminal_active()) return;
        if (method==CYCLE_DAMAGE) {
            g_eax=MEM32(f+32);
            g_ecx=MEM32(f+28);
            MEM32(f-4)=g_eax;
            MEM32(f-8)=g_ecx;
            MEM32(f-12)=g_esi;
            MEM32(f-16)=g_ebp;
            actorsvc_call(0x424ed2,FC_ENTRY(fc_guest_common_actor_method),f-20,0);
        } else {
            g_edx=MEM32(f+32);
            g_eax=MEM32(f+28);
            MEM32(f-4)=g_edx;
            MEM32(f-8)=g_eax;
            MEM32(f-12)=g_esi;
            MEM32(f-16)=g_ebp;
            actorsvc_call(0x424eff,FC_ENTRY(fc_guest_encounter),f-20,0);
        }
    }
    /* Both handlers join with four arguments still on the stack.
       Their callbacks can change the route and health before this test. */
    g_eax=actorsvc_word(g_esi+PC_ANIMATED_ROUTE_FLAGS);
    g_esp=f;
    if (!(g_eax&FC_ROUTE_CAN_FALL) || !fc_actor_dying(actorsvc_half(g_esi+PC_ACTOR_HEALTH))) return;
    uint32_t height=actorsvc_half(g_esi+PC_ANIMATED_ROUTE+PC_ROUTE_HEIGHT);
    if ((int16_t)height<=0) return;
    fc_frame_cmp16(height,0);
    ACTORSVC_INVOKE(f,0x424f30,FC_ENTRY(fc_guest_falladmit),g_esi);
}

/* A missing terminal clip delegates without reading the state byte. */
static int svc_cycle_terminal(uint32_t f) {
    if (!svc_cycle_model()) return 0;
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+PC_TERMINAL_CLIP));
    fc_frame_cmp8(g_eax,FC_TERMINAL_NO_CLIP);
    if ((uint8_t)g_eax==FC_TERMINAL_NO_CLIP) return 0;
    g_ecx=fc_frame_low8(g_ecx,actorsvc_byte(g_esi+PC_TERMINAL_STATE));
    enum FcTerminalAction action=fc_terminal_death((uint8_t)g_ecx);
    if (action!=FC_TERMINAL_START) {
        fc_frame_cmp8(g_ecx,FC_TERMINAL_PLAYING);
        if (action==FC_TERMINAL_DELEGATE) return 0;
        actorsvc_store16(g_esi+PC_ACTOR_HEALTH,FC_TERMINAL_HEALTH);
        return 1;
    }
    g_ebp=actorsvc_word(g_esi+PC_ANIMATED_ROUTE_FLAGS)|FC_ROUTE_STOP;
    g_ebx=actorsvc_word(g_esi+PC_ACTOR_FLAGS)|FC_TERMINAL_ACTOR_FLAG;
    g_ecx=1;
    g_eax&=255;
    g_edx=g_esi+PC_ANIMATED_CLOCK;
    player_test(g_ebx);
    MEM32(f-4)=FC_FRAME_INITIAL;
    MEM32(f-8)=1;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_edx;
    actorsvc_store16(g_esi+PC_ACTOR_HEALTH,FC_TERMINAL_HEALTH);
    actorsvc_store8(g_esi+PC_TERMINAL_STATE,FC_TERMINAL_PLAYING);
    actorsvc_store(g_esi+PC_ANIMATED_ROUTE_FLAGS,g_ebp);
    actorsvc_store(g_esi+PC_ACTOR_FLAGS,g_ebx);
    actorsvc_call(0x424fa4,FC_ENTRY(fc_guest_clip_select),f-20,4);
    /* Read the effect after clip selection. Keep the high byte of its
       first frame in DX and the high word of the clock address in ECX. */
    uint8_t kind=actorsvc_byte(g_esi+PC_ACTOR_DAMAGE_KIND);
    g_edx=fc_frame_low8(g_edx,actorsvc_byte(g_esi+PC_IMPACT_SELECTOR));
    g_eax=fc_frame_low8(g_eax,fc_impact_damage_mask(kind));
    g_ecx=fc_frame_low16(g_ecx,(uint8_t)g_eax);
    fc_frame_test16(0,0);
    ACTORSVC_INVOKE(f,0x424fc3,FC_ENTRY(fc_guest_impactrequest),g_edx,g_esi,0,g_ecx,0);
    return 1;
}

static void svc_cycle_commands(uint32_t f,enum SvcCycle phase) {
    if (phase==CYCLE_FILTER) {
        if (!svc_terminal_active()) return;
        g_edi=0;
        g_ebp=pc_inbox_slot(g_esi,0);
        phase=CYCLE_READ;
    }
    while (phase!=CYCLE_RESTORE) {
        if (phase==CYCLE_READ) {
            g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_ebp));
            uint32_t code=(uint8_t)g_eax;
            fc_frame_test8(code,code);
            if (!code) break;
            if (fc_frame_command(code)!=FC_PASS) {
                /* Compact in place, then inspect the same slot again. */
                fc_frame_cmp8(code,0x34);
                ACTORSVC_INVOKE(f,0x425056,FC_ENTRY(fc_guest_remove_pair),g_esi,g_edi);
            } else {
                ++g_edi;
                g_ebp+=PC_MESSAGE_BYTES;
            }
        }
        player_sub(g_edi,FC_INBOX_SIZE);
        if ((int32_t)g_edi>=FC_INBOX_SIZE) break;
        phase=CYCLE_READ;
    }
    g_ebp=MEM32(f+20);
}

static int svc_cycle_frame(uint32_t f,enum SvcCycle phase) {
    if (phase==CYCLE_TICK) {
        g_esi=MEM32(f+24);
        g_edx=actorsvc_word(g_esi+PC_ACTOR_MODEL);
        g_eax=actorsvc_word(g_edx+PC_ANIMATED_MODEL_CLIPS);
        if (!g_eax) return 0;
        g_eax=actorsvc_word(g_esi+PC_ANIMATED_CLOCK+PC_ANIM_CLIP);
        if (actorsvc_byte(g_eax+PC_CLIP_KIND)==1) g_ebx=MEM32(f+28);
        else g_ebx=actorsvc_word(g_esi+PC_VEHICLE_SPEED)*MEM32(f+28);
        phase=CYCLE_FILTER;
    }
    svc_cycle_commands(f,phase);
    g_ecx=g_esi+PC_ANIMATED_CLOCK;
    ACTORSVC_INVOKE(f,0x425078,FC_ENTRY(fc_guest_clip_step),g_esi,g_ecx,g_ebx,0);
    g_edx=actorsvc_i16(g_esi+PC_ANIMATED_CLOCK+PC_ANIM_FRAME);
    g_edi=g_eax;
    g_eax=g_esi+PC_ACTOR_MODEL;
    ACTORSVC_INVOKE(f,0x42508e,FC_ENTRY(fc_guest_frame_bounds),g_eax,g_edx);
    /* Both children precede the class and state recheck. Completion
       restores negative health and skips firing and motion this tick. */
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+PC_ACTOR_CLASS));
    uint32_t packet=g_edi;
    g_edi=fc_asr32(packet,1);
    if (!fc_terminal_event((uint8_t)g_eax,packet)) return 0;
    if (actorsvc_byte(g_esi+PC_TERMINAL_STATE)!=FC_TERMINAL_PLAYING) return 0;
    actorsvc_store16(g_esi+PC_ACTOR_HEALTH,UINT16_MAX);
    actorsvc_store8(g_esi+PC_TERMINAL_STATE,FC_TERMINAL_DONE);
    return 1;
}

static void svc_cycle_tick(uint32_t f,enum SvcCycle phase) {
    if (svc_cycle_frame(f,phase)) return;
    g_ecx=actorsvc_word(g_esi+PC_ANIMATED_CADENCE+PC_CADENCE_CONFIG);
    g_eax=g_esi+PC_ANIMATED_CADENCE;
    player_test(g_ecx);
    if (g_ecx) {
        g_ecx=MEM32(f+28);
        ACTORSVC_INVOKE(f,0x4250dc,FC_ENTRY(fc_guest_cadenceupdate),g_eax,g_ecx,g_esi,0,1);
    }
    /* After the weapon callback, hand the live actor and the elapsed
       time from its tick message to fc_guest_routecontact. */
    uint32_t actor=g_esi;
    uint32_t elapsed=g_edx=MEM32(f+28);
    ACTORSVC_INVOKE(f,0x4250eb,FC_ENTRY(fc_guest_routecontact),g_ebp,actor,elapsed);
}

static void svc_cycle_release(uint32_t f) {
    uint32_t index=actorsvc_half(g_esi+PC_ANIMATED_ROUTE+PC_ROUTE_CURRENT);
    if ((int16_t)index>=0) {
        g_ecx=actorsvc_word(g_esi+PC_ANIMATED_ROUTE+PC_ROUTE_GRAPH);
        if ((int16_t)index<(int16_t)actorsvc_half(g_ecx+PC_ROUTE_COUNT)) {
            g_ecx=pc_route_node(g_ecx,index)+PC_NODE_TAIL;
            FcRouteTraffic traffic=fc_route_traffic(actorsvc_byte(g_ecx),0);
            if (traffic.write) {
                g_edx=fc_frame_low8(g_edx,actorsvc_byte(g_ecx)&0xf0);
                actorsvc_store8(g_ecx,fc_route_update_traffic((uint8_t)g_edx,traffic));
            }
        }
    }
    g_eax=actorsvc_word(g_esi+PC_ANIMATED_ROUTE_FLAGS);
    fc_frame_test8(g_eax>>8,FC_ROUTE_PLATFORM>>8);
    if (g_eax&FC_ROUTE_PLATFORM) ACTORSVC_INVOKE(f,0x425174,FC_ENTRY(fc_guest_floorunlink),g_esi);
}

static void svc_cycle_common(uint32_t f) {
    g_ecx=MEM32(f+32);
    ACTORSVC_INVOKE(f,0x425184,FC_ENTRY(fc_guest_common_actor_method),g_ebp,g_esi,g_edi,g_ecx);
}

static void svc_cycle_color(uint32_t f) {
    g_eax=MEM32(f+24);
    if (svc_animated_class(g_eax)) {
        g_ecx=actorsvc_word(g_eax+PC_ACTOR_MODEL);
        g_edx=actorsvc_word(g_ecx+PC_ANIMATED_MODEL_CLIPS);
        player_test(g_edx);
        if (g_edx) {
            player_test(0);
            g_edx=actorsvc_byte(g_eax+PC_ANIMATED_COLOR);
            g_eax=g_edx;
            return;
        }
    }
    g_eax=1;
}

static void svc_cycle(uint32_t f,enum SvcCycle method) {
    switch (method) {
    case CYCLE_SIZE: g_eax=PC_ANIMATED_BYTES; break;
    case CYCLE_INIT:
        g_eax=MEM32(f+32);
        g_ecx=MEM32(f+28);
        g_edx=MEM32(f+24);
        ACTORSVC_INVOKE(f,0x424e9d,FC_ENTRY(fc_guest_animatedinit),g_ebp,g_edx,g_ecx,g_eax);
        player_test(g_eax=0);
        break;
    case CYCLE_DAMAGE:
    case CYCLE_CONTACT:
    case CYCLE_AFTER_HIT:
        svc_cycle_hit(f,method);
        player_test(g_eax=0);
        break;
    case CYCLE_TERMINAL:
        if (svc_cycle_terminal(f)) player_test(g_eax=0);
        else svc_cycle_common(f);
        break;
    case CYCLE_EVENT:
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        ACTORSVC_INVOKE(f,0x424ff3,FC_ENTRY(fc_guest_followcontact),g_ebp,g_ecx,g_eax);
        player_test(g_eax=0);
        break;
    case CYCLE_TICK:
    case CYCLE_FILTER:
    case CYCLE_READ:
    case CYCLE_NEXT:
    case CYCLE_RESTORE:
        svc_cycle_tick(f,method);
        player_test(g_eax=0);
        break;
    case CYCLE_QUERY:
        player_sub(g_edi,6);
        if (g_edi==6) g_eax=actorsvc_i16(MEM32(f+24)+PC_ANIMATED_ROUTE+PC_ROUTE_SELECTOR);
        else svc_cycle_common(f);
        break;
    case CYCLE_DRAW:
        if (svc_cycle_model()) {
            g_edx=fc_frame_low8(g_edx,actorsvc_byte(g_esi+PC_ANIMATED_COLOR));
            ACTORSVC_INVOKE(f,0x425127,FC_ENTRY(fc_guest_actordraw),g_esi,g_edx);
        } else svc_cycle_common(f);
        break;
    case CYCLE_RELEASE:
    case CYCLE_COMMON:
        if (method==CYCLE_RELEASE) svc_cycle_release(f);
        svc_cycle_common(f);
        break;
    case CYCLE_COLOR: svc_cycle_color(f); break;
    case CYCLE_HEADING: g_eax=actorsvc_i16(MEM32(f+24)+PC_ANIMATED_ROUTE+PC_ROUTE_YAW); break;
    }
    fc_frame_return(f+16);
}

/* Ordinary PA tank templates use class 5. This handler also serves
   other animated actors. Follow fc_guest_routepick for the junction. */
void fc_guest_animated_actor_method(void) {
    static const enum SvcCycle methods[]={
        [FC_ACTOR_SIZE_METHOD]=CYCLE_SIZE, [FC_ACTOR_INIT_METHOD]=CYCLE_INIT, [3]=CYCLE_DRAW,
        [FC_ACTOR_DEATH_METHOD]=CYCLE_TERMINAL, [FC_ACTOR_RELEASE_METHOD]=CYCLE_RELEASE,
        [FC_ACTOR_TICK_METHOD]=CYCLE_TICK, [7]=CYCLE_COMMON, [8]=CYCLE_COMMON,
        [FC_HIT_PACKET]=CYCLE_DAMAGE, [10]=CYCLE_COMMON, [FC_HIT_CONTACT]=CYCLE_CONTACT,
        [12]=CYCLE_QUERY, [13]=CYCLE_EVENT, [FC_HIT_IMPACT]=CYCLE_DAMAGE,
        [15]=CYCLE_HEADING, [16]=CYCLE_COLOR
    };
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_ebp=MEM32(sp+4);
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+12);
#ifdef FC_DESKTOP_PLAYER
    if (g_ebp==FC_ACTOR_TICK_METHOD) fc_session_animated_tick(g_esi);
#endif
    g_eax=g_ebp-1;
    player_sub(g_eax,15);
    if (g_eax<=15) FC_SWITCH(0x4251d0+4*g_eax);
    svc_cycle(sp-16,g_eax<=15?methods[g_ebp]:CYCLE_COMMON);
}

void fc_guest_resume_animated_actor_method_0(void) { svc_cycle(g_esp,CYCLE_SIZE); }
void fc_guest_resume_animated_actor_method_1(void) { svc_cycle(g_esp,CYCLE_INIT); }
void fc_guest_resume_animated_actor_method_2(void) { svc_cycle(g_esp,CYCLE_DAMAGE); }
void fc_guest_resume_animated_actor_method_3(void) { svc_cycle(g_esp,CYCLE_CONTACT); }
void fc_guest_resume_animated_actor_method_4(void) { svc_cycle(g_esp+16,CYCLE_AFTER_HIT); }
void fc_guest_resume_animated_actor_method_5(void) { svc_cycle(g_esp,CYCLE_TERMINAL); }
void fc_guest_resume_animated_actor_method_6(void) { svc_cycle(g_esp,CYCLE_EVENT); }
void fc_guest_resume_animated_actor_method_7(void) { svc_cycle(g_esp,CYCLE_TICK); }
void fc_guest_resume_animated_actor_method_8(void) { svc_cycle(g_esp,CYCLE_FILTER); }
void fc_guest_resume_animated_actor_method_9(void) { svc_cycle(g_esp,CYCLE_READ); }
void fc_guest_resume_animated_actor_method_10(void) { svc_cycle(g_esp,CYCLE_NEXT); }
void fc_guest_resume_animated_actor_method_11(void) { svc_cycle(g_esp,CYCLE_RESTORE); }
void fc_guest_resume_animated_actor_method_12(void) { svc_cycle(g_esp,CYCLE_QUERY); }
void fc_guest_resume_animated_actor_method_13(void) { svc_cycle(g_esp,CYCLE_DRAW); }
void fc_guest_resume_animated_actor_method_14(void) { svc_cycle(g_esp,CYCLE_RELEASE); }
void fc_guest_resume_animated_actor_method_15(void) { svc_cycle(g_esp,CYCLE_COMMON); }
void fc_guest_resume_animated_actor_method_16(void) { svc_cycle(g_esp,CYCLE_COLOR); }
void fc_guest_resume_animated_actor_method_17(void) { svc_cycle(g_esp,CYCLE_HEADING); }

void fc_guest_animatedinit(void) {
    uint32_t sp=g_esp,f=sp-12;
    g_eax=MEM32(sp+16);
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+12);
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+8);
    MEM32(f)=g_edi;
    ACTORSVC_INVOKE(f,0x425227,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_esi,g_ebx,g_eax);
    g_edi=actorsvc_word(g_ebx+PC_ANIMATED_DEFINITION);
    g_edx=g_esi+PC_ANIMATED_CADENCE;
    g_eax=g_edi+PC_ANIMATED_DEF_CADENCE;
    ACTORSVC_INVOKE(f,0x42523d,FC_ENTRY(fc_guest_cadenceinit),g_eax,g_edx);
    uint32_t refs=actorsvc_word(g_ebx+PC_ANIMATED_BUNDLE);
    g_eax=actorsvc_word(refs+PC_ANIMATED_BUNDLE_GRAPH);
    g_ecx=g_esi+PC_ANIMATED_ROUTE;
    g_edx=g_edi+PC_ANIMATED_DEF_ROUTE;
    ACTORSVC_INVOKE(f,0x42525c,FC_ENTRY(fc_guest_routestart),g_edx,g_ecx,g_eax,g_esi,g_esi+PC_ACTOR_X);
    ACTORSVC_INVOKE(f,0x425265,FC_ENTRY(fc_guest_vehiclepose),g_esi);
    g_ecx=actorsvc_word(g_esi+PC_ACTOR_MODEL);
    /* This reset precedes both gates, even when a derived class uses
       the same bytes for its first attachment. */
    actorsvc_store8(g_esi+PC_TERMINAL_STATE,FC_TERMINAL_READY);
    if (actorsvc_word(g_ecx+PC_ANIMATED_MODEL_CLIPS)) {
        uint32_t clip=0;
        if (actorsvc_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_ANIMATED) {
            actorsvc_store8(g_esi+PC_TERMINAL_CLIP,actorsvc_byte(g_edi+PC_ANIMATED_DEF_TERMINAL));
            g_edx=fc_frame_low8(g_edx,actorsvc_byte(g_edi+PC_ANIMATED_DEF_COLOR)|1);
            actorsvc_store8(g_esi+PC_ANIMATED_COLOR,g_edx);
            clip=actorsvc_byte(g_edi+PC_ANIMATED_DEF_CLIP);
        }
        player_test(0);
        g_ecx=actorsvc_word(g_ecx+PC_ANIMATED_MODEL_CLIPS);
        g_eax=g_esi+PC_ANIMATED_CLOCK;
        ACTORSVC_INVOKE(f,0x4252b0,FC_ENTRY(fc_guest_clip_initialize),g_ecx,g_eax,1,clip);
    }
    uint32_t index=actorsvc_i16(g_esi+PC_ANIMATED_MODEL_FRAME);
    g_ecx=actorsvc_word(g_esi+PC_ACTOR_MODEL);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_edx=actorsvc_word(g_ecx+PC_MODEL_CONTACT_BOXES);
    g_ecx=g_esi+PC_ACTOR_BASIS;
    player_shift(index<<4,(index>>28)&1);
    g_eax=pc_contact_boxes(g_edx,index);
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_ecx;
    actorsvc_call(0x4252d2,FC_ENTRY(fc_guest_model_point),f-16,3);
    g_eax=actorsvc_word(g_esi+PC_ANIMATED_ROUTE_FLAGS);
    fc_frame_test8(g_eax>>8,FC_ROUTE_PLATFORM>>8);
    if (g_eax&FC_ROUTE_PLATFORM) ACTORSVC_INVOKE(f,0x4252e8,FC_ENTRY(fc_guest_platformregister),g_esi,0);
    g_edi=MEM32(f);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

#include "gameplay/combat/native_cadence.h"

static void svc_begin_fall(uint32_t f) {
    g_ecx=actorsvc_word(g_esi+PC_ANIMATED_ROUTE_FLAGS);
    uint32_t high=g_esi+PC_ANIMATED_CADENCE+PC_CADENCE_FLAGS_HIGH;
    actorsvc_store8(high,actorsvc_byte(high)|(FC_CADENCE_DISABLED>>8));
    g_eax=actorsvc_i16(g_esi+PC_ANIMATED_ROUTE+PC_ROUTE_PITCH);
    g_ecx|=FC_ROUTE_FALLING;
    player_test(g_ecx);
    actorsvc_store(g_esi+PC_FALL_SPEED,0);
    actorsvc_store(g_esi+PC_ANIMATED_ROUTE_FLAGS,g_ecx);
    g_ecx=fc_frame_low16(g_ecx,actorsvc_half(g_esi+PC_ANIMATED_ROUTE+PC_ROUTE_BANK_AMOUNT));
    actorsvc_store(g_esi+PC_FALL_PITCH,g_eax);
    actorsvc_store16(g_esi+PC_FALL_ROLL,g_ecx);
    /* The initial roll is already stored. Select its rate using a
       second draw and a fresh read of the bank angle. */
    actorsvc_call(0x42536a,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_ecx=fc_frame_low16(g_ecx,actorsvc_half(g_esi+PC_ANIMATED_ROUTE+PC_ROUTE_BANK_AMOUNT));
    FcFallStep step=fc_fall_step((int16_t)g_ecx,g_eax);
    g_eax=step.rate;
    if (step.repeat) actorsvc_store16(g_esi+PC_FALL_RATE,g_eax);
    actorsvc_store16(g_esi+PC_FALL_RATE,g_eax);
    g_eax=actorsvc_word(g_esi+PC_ANIMATED_ROUTE_FLAGS);
    uint32_t keep=~(uint32_t)FC_FALL_CLEAR_FLAGS;
    fc_frame_test8(g_eax,keep);
    g_eax&=keep;
    actorsvc_store(g_esi+PC_ANIMATED_ROUTE_FLAGS,g_eax);
    actorsvc_store16(g_esi+PC_ACTOR_HEALTH,0);
}

void fc_guest_falladmit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    uint32_t phase=actorsvc_word(g_esi+PC_ANIMATED_ROUTE_FLAGS)>>30;
    enum FcFallAdmission action=fc_fall_admission(phase);
    if (action!=FC_FALL_DRAW) {
        player_flags(FK_DEC,phase,1,0);
        g_eax=phase-1;
        if (action==FC_FALL_HOLD_ZERO) actorsvc_store16(g_esi+PC_ACTOR_HEALTH,0);
    } else {
        player_sub(g_eax=0,0);
        actorsvc_call(0x42531c,FC_ENTRY(fc_guest_rng_draw_primary),sp-8,0);
        uint32_t draw=g_eax;
        g_eax&=FC_FALL_DRAW_MASK;
        fc_frame_cmp8(g_eax,FC_FALL_ACCEPTED_COUNT);
        if (fc_fall_accepted(draw)) svc_begin_fall(sp-4);
    }
    fc_frame_return_esi(sp);
}

#include "rewrite_part_layout.h"

/* The request points into the same frame. The common initializer takes
   the parent's current health as the part's starting maximum. The socket
   call fills three position words. Leave other gaps as caller scratch. */
void fc_guest_componentfactory(void) {
    uint32_t sp=g_esp,request=sp-PC_PART_FACTORY_BYTES,f=request-4;
    uint32_t descriptor=request+PC_PART_REQUEST_BYTES;
    MEM32(f)=g_ebx;
    MEM32(request+PC_HINGE_DEFINITION)=descriptor;
    MEM8(descriptor+PC_HINGE_DEF_FLAGS)=MEM8(sp+20);
    uint32_t actor=MEM32(sp+4);
    MEM32(descriptor+PC_HINGE_DEF_MODEL_SLOT)=MEM32(sp+28);
    MEM32(descriptor+PC_PART_DEF_NUMBER)=actorsvc_half(actor+PC_ACTOR_NUMBER);
    MEM8(descriptor+PC_PART_DEF_GROUP)=actorsvc_byte(actor+PC_ACTOR_GROUP);
    MEM8(descriptor+PC_PART_DEF_TEAM)=actorsvc_byte(actor+PC_ACTOR_TEAM);
    uint32_t flags=fc_part_inherited_flags(actorsvc_word(actor+PC_ACTOR_FLAGS));
    MEM32(request+PC_HINGE_BUNDLE)=0;
    MEM32(request+PC_PART_REQUEST_HOOKS)=0;
    MEM8(descriptor+PC_PART_DEF_BYTE_30)=0;
    MEM32(descriptor+PC_PART_DEF_ACTOR_FLAGS)=flags;
    uint32_t health=actorsvc_half(actor+PC_ACTOR_HEALTH);
    MEM8(descriptor+PC_PART_DEF_CHANNEL)=0;
    uint32_t kind=actorsvc_byte(actor+PC_ACTOR_DAMAGE_KIND);
    MEM16(descriptor+PC_PART_DEF_HEALTH)=health;
    MEM16(descriptor+PC_PART_DEF_CONTACT_DAMAGE)=actorsvc_half(actor+PC_ACTOR_CONTACT_DAMAGE);
    MEM8(descriptor+PC_PART_DEF_DAMAGE_KIND)=fc_part_damage_kind(kind);
    uint32_t first=actorsvc_byte(actor+PC_ACTOR_ROUTE_FIRST);
    MEM32(descriptor+PC_HINGE_DEF_SPEED)=MEM32(sp+8);
    MEM8(descriptor+PC_PART_DEF_ROUTE_FIRST)=first;
    uint32_t second=actorsvc_byte(actor+PC_ACTOR_ROUTE_SECOND);
    MEM16(descriptor+PC_HINGE_DEF_HEADING)=MEM16(sp+12);
    g_ecx=MEM32(sp+16);
    MEM8(descriptor+PC_PART_DEF_ROUTE_SECOND)=second;
    g_edx=descriptor+PC_HINGE_DEF_POSITION;
    g_ebx=fc_frame_low8(g_ebx,MEM8(sp+24));
    MEM32(descriptor+PC_HINGE_DEF_PARENT)=actor;
    MEM32(f-4)=g_edx;
    player_add(actor,PC_ACTOR_MODEL);
    g_eax=actor+PC_ACTOR_MODEL;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_eax;
    MEM32(request+PC_PART_REQUEST_METHOD)=pc_constructed_callback(FC_CLASS_COMPOUND_PART);
    MEM8(descriptor+PC_PART_DEF_CLASS)=FC_CLASS_COMPOUND_PART;
    MEM8(descriptor+PC_HINGE_DEF_SOCKET)=g_ecx;
    MEM8(descriptor+PC_PART_DEF_BANDS)=g_ebx;
    actorsvc_call(0x426064,FC_ENTRY(fc_guest_frame_socket),f-16,3);
    g_eax=request;
    ACTORSVC_INVOKE(f,0x426071,FC_ENTRY(fc_guest_createactor),g_eax);
    g_ebx=MEM32(f);
    player_add(request,PC_PART_FACTORY_BYTES);
    g_esp=sp+4;
}

void fc_guest_carrierinit(void) {
    uint32_t sp=g_esp,f=sp-12;
    g_eax=MEM32(sp+16);
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+8);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+12);
    ACTORSVC_INVOKE(f,0x425f27,FC_ENTRY(fc_guest_animated_actor_method),g_ecx,g_esi,g_edi,g_eax);
    g_eax=actorsvc_word(g_edi+PC_ANIMATED_DEFINITION);
    g_ecx=fc_frame_low8(g_ecx,actorsvc_byte(g_eax+PC_OWNER_DEF_PART_FLAGS));
    g_ebp=fc_carrier_socket(g_ecx);
    uint32_t bank=actorsvc_word(g_edi+PC_ANIMATED_BUNDLE);
    g_edx=actorsvc_word(bank+PC_PART_MODEL_SLOTS);
    MEM32(f-4)=g_edx;
    g_edx=fc_frame_low8(g_edx,actorsvc_byte(g_eax+PC_CARRIER_DEF_BANDS));
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_ecx;
    uint32_t speed=actorsvc_i16(g_eax+PC_OWNER_DEF_SPEED);
    g_ecx=actorsvc_i16(g_eax+PC_OWNER_DEF_HEADING);
    MEM32(f-16)=g_ebp;
    MEM32(f-20)=g_ecx;
    g_edx=fc_part_speed((int16_t)speed);
    player_shift(g_edx,(speed>>24)&1);
    MEM32(f-24)=g_edx;
    MEM32(f-28)=g_esi;
    actorsvc_call(0x425f61,FC_ENTRY(fc_guest_componentfactory),f-32,7);
    actorsvc_store(g_esi+PC_ACTOR_PARTS,g_eax);
    actorsvc_store(g_esi+PC_ANIMATED_CADENCE,0);
    g_edx=actorsvc_word(g_eax+PC_ACTOR_FLAGS)|FC_PART_SPAWN_FLAG;
    player_test(g_edx);
    actorsvc_store(g_eax+PC_ACTOR_FLAGS,g_edx);
    g_eax=actorsvc_word(g_esi+PC_ACTOR_PARTS);
    ACTORSVC_INVOKE(f,0x425f89,FC_ENTRY(fc_guest_aggregatequeue),g_eax);
    g_edi=MEM32(f);
    g_esi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

static void svc_squad_component(uint32_t f) {
    /* Slot zero uses the initial cadence. For later armed parts, load
       the slot's cadence before the socket copies it from the owner. */
    if (g_ebx && fc_part_uses_cadence(actorsvc_byte(g_esi+PC_OWNER_DEF_PART_FLAGS+g_ebx))) {
        uint32_t actor=MEM32(f+24);
        g_edx=MEM32(f+32);
        g_ecx=actor+PC_ANIMATED_CADENCE;
        player_add(actor,PC_ANIMATED_CADENCE);
        ACTORSVC_INVOKE(f,0x4262fd,FC_ENTRY(fc_guest_cadenceinit),g_edx,g_ecx);
    }
    /* The cadence call can change both the model slot and definition bytes. */
    uint32_t request=MEM32(f+28);
    uint32_t bank=actorsvc_word(request+PC_ANIMATED_BUNDLE);
    uint32_t bands=fc_frame_low8(request,actorsvc_byte(g_esi+PC_SQUAD_DEF_BANDS+g_ebx));
    uint32_t model_slot=actorsvc_word(bank+g_edi);
    uint32_t flags=fc_frame_low8(bank,actorsvc_byte(g_esi+PC_OWNER_DEF_PART_FLAGS+g_ebx));
    MEM32(f-4)=model_slot;
    MEM32(f-8)=bands;
    uint32_t speed=actorsvc_i16(g_esi+PC_OWNER_DEF_SPEED);
    g_edx=actorsvc_i16(g_esi+PC_OWNER_DEF_HEADING);
    MEM32(f-12)=flags;
    g_ecx=MEM32(f+24);
    MEM32(f-16)=g_ebx;
    MEM32(f-20)=g_edx;
    g_eax=fc_part_speed((int16_t)speed);
    player_shift(g_eax,(speed>>24)&1);
    MEM32(f-24)=g_eax;
    MEM32(f-28)=g_ecx;
    actorsvc_call(0x42632d,FC_ENTRY(fc_guest_componentfactory),f-32,7);
    actorsvc_store(g_ebp,g_eax);
    g_ecx=actorsvc_word(g_eax+PC_ACTOR_FLAGS)|FC_PART_SPAWN_FLAG;
    actorsvc_store(g_eax+PC_ACTOR_FLAGS,g_ecx);
}

void fc_guest_squadinit(void) {
    uint32_t sp=g_esp,f=sp-16;
    g_eax=MEM32(sp+16);
    fc_frame_save(sp);
    g_ebp=MEM32(sp+8);
    g_esi=MEM32(sp+12);
    ACTORSVC_INVOKE(f,0x4262b5,FC_ENTRY(fc_guest_animated_actor_method),FC_ACTOR_INIT_METHOD,g_ebp,g_esi,g_eax);
    g_esi=actorsvc_word(g_esi+PC_ANIMATED_DEFINITION);
    g_ebp+=PC_ACTOR_PARTS;
    MEM32(sp+16)=g_esi+PC_SQUAD_DEF_CADENCE;
    for (g_ebx=0,g_edi=PC_PART_MODEL_SLOTS;g_ebx<FC_COMMAND_PART_LIMIT;
         g_ebx++,g_edi+=PC_PART_MODEL_STRIDE,g_ebp+=4) {
        g_edx=MEM32(sp+12);
        g_eax=actorsvc_word(g_edx+PC_ANIMATED_BUNDLE);
        if (actorsvc_word(g_eax+g_edi)) svc_squad_component(f);
        else actorsvc_store(g_ebp,0);
        g_ecx=MEM32(sp+16)+PC_SQUAD_CADENCE_STRIDE;
        MEM32(sp+16)=g_ecx;
    }
    /* The published span includes unused slots. */
    g_eax=MEM32(sp+8);
    actorsvc_store8(g_eax+PC_SQUAD_PART_COUNT,FC_COMMAND_PART_LIMIT);
    actorsvc_store(g_eax+PC_ANIMATED_CADENCE,0);
    player_test(g_eax=0);
    fc_frame_return(sp);
}

static void svc_owner_return_zero(uint32_t f) {
    player_test(g_eax=0);
    fc_frame_return(f+16);
}

/* Read the slot after the hit flag store. A band check takes the old
   signed health as an argument. Install the parent's health first and
   reload the slot for the callback, even when both values are equal. */
static void svc_share_health(uint32_t f,uint32_t parent,uint32_t slot,uint32_t site) {
    g_eax=actorsvc_word(slot);
    g_ecx=fc_frame_low8(g_ecx,actorsvc_byte(g_eax+PC_ACTOR_BANDS));
    if ((uint8_t)g_ecx) {
        uint32_t flags=actorsvc_word(g_eax+PC_ACTOR_FLAGS);
        if (!(flags&FC_ACTOR_SKIP_BANDS)) {
            fc_frame_test32(flags,FC_ACTOR_SKIP_BANDS);
            g_ecx=actorsvc_i16(g_eax+PC_ACTOR_HEALTH);
            g_edx=fc_frame_low16(g_edx,actorsvc_half(parent+PC_ACTOR_HEALTH));
            MEM32(f-4)=g_ecx;
            actorsvc_store16(g_eax+PC_ACTOR_HEALTH,g_edx);
            g_eax=actorsvc_word(slot);
            MEM32(f-8)=g_eax;
            actorsvc_call(site,FC_ENTRY(fc_guest_healthrefresh),f-12,2);
            return;
        }
    }
    g_ecx=fc_frame_low16(g_ecx,actorsvc_half(parent+PC_ACTOR_HEALTH));
    actorsvc_store16(g_eax+PC_ACTOR_HEALTH,g_ecx);
}

static void svc_carrier_draw(uint32_t f) {
    g_edi=MEM32(f+24);
    uint32_t flags=actorsvc_byte(g_edi+PC_ACTOR_FLAGS);
    if (flags&FC_COMMAND_HIDDEN) return;
    fc_frame_test8(flags,FC_COMMAND_HIDDEN);
    g_ebx=MEM32(f+32);
    g_ebp=MEM32(f+28);
    ACTORSVC_INVOKE(f,0x425772,FC_ENTRY(fc_guest_common_actor_method),g_esi,g_edi,g_ebp,g_ebx);
    g_eax=actorsvc_word(g_edi+PC_ACTOR_PARTS);
    if (g_eax) {
        player_test(g_eax);
        ACTORSVC_INVOKE(f,0x42578c,FC_ENTRY(fc_guest_common_actor_method),g_esi,g_eax,g_ebp,g_ebx);
    }
}

/* A carrier copies health before the part step. It neither tests the
   detached bit nor requests a band check during this tick. */
static void svc_carrier_tick(uint32_t f) {
    g_eax=MEM32(f+32);
    g_ebx=MEM32(f+28);
    g_edi=MEM32(f+24);
    ACTORSVC_INVOKE(f,0x4257ab,FC_ENTRY(fc_guest_animated_actor_method),g_esi,g_edi,g_ebx,g_eax);
    g_eax=actorsvc_word(g_edi+PC_ACTOR_PARTS);
    if (!g_eax) return;
    player_test(g_eax);
    g_ecx=fc_frame_low16(g_ecx,actorsvc_half(g_edi+PC_ACTOR_HEALTH));
    MEM32(f-4)=g_ebx;
    actorsvc_store16(g_eax+PC_ACTOR_HEALTH,g_ecx);
    g_edx=actorsvc_word(g_edi+PC_ACTOR_PARTS);
    MEM32(f-8)=g_edx;
    actorsvc_call(0x4257d1,FC_ENTRY(fc_guest_hingestep),f-12,2);
}

static void svc_carrier_health(uint32_t f) {
    svc_share_health(f,g_edi,g_edi+PC_ACTOR_PARTS,0x425844);
    svc_owner_return_zero(f);
}

static void svc_carrier(uint32_t f,enum FcPartOwnerAction method) {
    switch (method) {
    case FC_OWNER_SIZE:
        g_eax=PC_CARRIER_BYTES;
        fc_frame_return(f+16);
        return;
    case FC_OWNER_INIT:
        g_eax=MEM32(f+32);
        g_ecx=MEM32(f+28);
        g_edx=MEM32(f+24);
        ACTORSVC_INVOKE(f,0x425749,FC_ENTRY(fc_guest_carrierinit),g_esi,g_edx,g_ecx,g_eax);
        break;
    case FC_OWNER_DRAW:
        svc_carrier_draw(f);
        break;
    case FC_OWNER_TICK:
        svc_carrier_tick(f);
        break;
    case FC_OWNER_DAMAGE: {
        g_eax=MEM32(f+32);
        g_ecx=MEM32(f+28);
        g_edi=MEM32(f+24);
        ACTORSVC_INVOKE(f,0x4257f0,FC_ENTRY(fc_guest_animated_actor_method),g_esi,g_edi,g_ecx,g_eax);
        g_eax=actorsvc_word(g_edi+PC_ACTOR_PARTS);
        if (!g_eax) break;
        g_edx=actorsvc_word(g_edi+PC_ACTOR_FLAGS);
        g_ecx=FC_ACTOR_HIT;
        uint32_t flags=actorsvc_word(g_eax+PC_ACTOR_FLAGS);
        actorsvc_store(g_eax+PC_ACTOR_FLAGS,fc_part_hit_flags(g_edx,flags,g_ecx));
        svc_carrier_health(f);
        return;
    }
    case FC_OWNER_RELEASE:
    case FC_OWNER_COMMON:
        /* Mark the part for the active pass. The link survives here,
           even for a part whose identity is already zero. */
        if (method==FC_OWNER_RELEASE) {
            g_eax=actorsvc_word(g_ecx+PC_ACTOR_PARTS);
            player_test(g_eax);
            if (g_eax) actorsvc_store16(g_eax+PC_ACTOR_HEALTH,FC_CARRIER_RELEASE_HEALTH);
        }
        g_edx=MEM32(f+32);
        g_eax=MEM32(f+28);
        ACTORSVC_INVOKE(f,0x42587e,FC_ENTRY(fc_guest_animated_actor_method),g_esi,g_ecx,g_eax,g_edx);
        fc_frame_return(f+16);
        return;
    }
    svc_owner_return_zero(f);
}

void fc_guest_single_part_owner_method(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_ecx=MEM32(sp+8);
    g_esi=MEM32(sp+4);
    g_eax=g_esi-1;
    player_sub(g_eax,13);
    if (g_eax<=13) FC_SWITCH(0x42588c+4*g_eax);
    svc_carrier(sp-16,fc_part_owner_action(g_esi));
}

void fc_guest_resume_single_part_owner_method_0(void) { svc_carrier(g_esp,FC_OWNER_SIZE); }
void fc_guest_resume_single_part_owner_method_1(void) { svc_carrier(g_esp,FC_OWNER_INIT); }
void fc_guest_resume_single_part_owner_method_2(void) { svc_carrier(g_esp,FC_OWNER_DRAW); }
void fc_guest_resume_single_part_owner_method_3(void) { svc_carrier(g_esp,FC_OWNER_TICK); }
void fc_guest_resume_single_part_owner_method_4(void) { svc_carrier(g_esp,FC_OWNER_DAMAGE); }
void fc_guest_resume_single_part_owner_method_5(void) { svc_carrier_health(g_esp); }
void fc_guest_resume_single_part_owner_method_6(void) { svc_carrier(g_esp,FC_OWNER_RELEASE); }
void fc_guest_resume_single_part_owner_method_7(void) { svc_carrier(g_esp,FC_OWNER_COMMON); }

#include "native_actor_selection.h"

enum SvcSquadPhase { SQUAD_PROPAGATE,SQUAD_READ,SQUAD_STORE,SQUAD_NEXT };

static void svc_squad_draw(uint32_t f) {
    g_ebx=MEM32(f+24);
    uint32_t flags=actorsvc_byte(g_ebx+PC_ACTOR_FLAGS);
    if (flags&FC_COMMAND_HIDDEN) return;
    fc_frame_test8(flags,FC_COMMAND_HIDDEN);
    g_ebp=MEM32(f+32);
    g_ecx=MEM32(f+28);
    g_edx=MEM32(f+20);
    ACTORSVC_INVOKE(f,0x4260e4,FC_ENTRY(fc_guest_common_actor_method),g_edx,g_ebx,g_ecx,g_ebp);
    if (!fc_squad_in_span(0,actorsvc_byte(g_ebx+PC_SQUAD_PART_COUNT))) return;
    g_esi=0;
    g_edi=g_ebx+PC_ACTOR_PARTS;
    do {
        g_eax=actorsvc_word(g_edi);
        if (g_eax) {
            player_test(g_eax);
            g_ecx=MEM32(f+28);
            g_edx=MEM32(f+20);
            ACTORSVC_INVOKE(f,0x426111,FC_ENTRY(fc_guest_common_actor_method),g_edx,g_eax,g_ecx,g_ebp);
        }
        g_eax=actorsvc_i8(g_ebx+PC_SQUAD_PART_COUNT);
        g_esi++;
        g_edi+=4;
    } while (fc_squad_in_span(g_esi,g_eax));
}

static void svc_squad_tick(uint32_t f) {
    g_edx=MEM32(f+32);
    uint32_t elapsed=g_ebp=MEM32(f+28);
    uint32_t owner=g_esi=MEM32(f+24);
    ACTORSVC_INVOKE(f,0x42613c,FC_ENTRY(fc_guest_animated_actor_method),g_ecx,owner,elapsed,g_edx);

    /* Each occupied slot gets fc_guest_hingestep after the owner's
       animation. A part can change the span before the next slot. */
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(owner+PC_SQUAD_PART_COUNT));
    g_edi=0;
    if (!fc_squad_in_span(0,g_eax)) return;
    g_ebx=owner+PC_ACTOR_PARTS;
    do {
        uint32_t part=g_eax=actorsvc_word(g_ebx);
        if (part) {
            player_test(part);
            ACTORSVC_INVOKE(f,0x42615f,FC_ENTRY(fc_guest_hingestep),part,elapsed);
        }
        g_eax=actorsvc_i8(owner+PC_SQUAD_PART_COUNT);
        g_edi++;
        g_ebx+=4;
    } while (fc_squad_in_span(g_edi,g_eax));
}

/* Retire each identified part, then clear the original slot, even if
   the callback changed it. A zero ID still leaves a slot to clear. */
static void svc_squad_release(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_ebx+PC_SQUAD_PART_COUNT));
    g_edi=0;
    fc_frame_test8(g_eax,g_eax);
    if (fc_squad_in_span(0,g_eax)) {
        g_esi=g_ebx+PC_ACTOR_PARTS;
        do {
            g_eax=actorsvc_word(g_esi);
            if (g_eax) {
                g_ecx=actorsvc_word(g_eax+PC_ACTOR_ID);
                player_test(g_ecx);
                if (fc_roster_member(g_ecx)) ACTORSVC_INVOKE(f,0x426192,FC_ENTRY(fc_guest_retireactor),g_eax);
                actorsvc_store(g_esi,0);
            }
            g_ecx=actorsvc_i8(g_ebx+PC_SQUAD_PART_COUNT);
            g_edi++;
            g_esi+=4;
            player_sub(g_edi,g_ecx);
        } while (fc_squad_in_span(g_edi,g_ecx));
    }
    g_ecx=MEM32(f+20);
}

/* The tick has already stepped every present part, including detached
   ones. Start a fresh health pass here or after a damage callback. Each
   continuation keeps its live slot, hit mask and pending store. */
static void svc_squad_propagate(uint32_t f,enum SvcSquadPhase phase) {
    if (phase==SQUAD_PROPAGATE) {
        g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+PC_SQUAD_PART_COUNT));
        g_ebp=0;
        if (!fc_squad_in_span(0,g_eax)) {
            svc_owner_return_zero(f);
            return;
        }
        g_edi=g_esi+PC_ACTOR_PARTS;
        g_ebx=FC_ACTOR_HIT;
        phase=SQUAD_READ;
    }
    do {
        if (phase==SQUAD_READ) {
            g_eax=actorsvc_word(g_edi);
            if (g_eax && fc_part_attached(actorsvc_byte(g_eax+PC_HINGE_FLAGS))) {
                uint32_t flags=actorsvc_word(g_esi+PC_ACTOR_FLAGS);
                uint32_t child=actorsvc_word(g_eax+PC_ACTOR_FLAGS);
                g_ecx=fc_part_hit_flags(flags,child,g_ebx);
                phase=SQUAD_STORE;
            }
        }
        if (phase==SQUAD_STORE) {
            actorsvc_store(g_eax+PC_ACTOR_FLAGS,g_ecx);
            svc_share_health(f,g_esi,g_edi,0x42623b);
        }
        g_edx=actorsvc_i8(g_esi+PC_SQUAD_PART_COUNT);
        g_ebp++;
        g_edi+=4;
        phase=SQUAD_READ;
    } while (fc_squad_in_span(g_ebp,g_edx));
    svc_owner_return_zero(f);
}

static void svc_squad(uint32_t f,enum FcPartOwnerAction method) {
    switch (method) {
    case FC_OWNER_SIZE: g_eax=PC_SQUAD_BYTES; break;
    case FC_OWNER_INIT:
        g_edx=MEM32(f+28);
        g_eax=MEM32(f+24);
        ACTORSVC_INVOKE(f,0x4260b9,FC_ENTRY(fc_guest_squadinit),g_ecx,g_eax,g_edx,MEM32(f+32));
        break;
    case FC_OWNER_DRAW:
        svc_squad_draw(f);
        svc_owner_return_zero(f);
        return;
    case FC_OWNER_RELEASE:
    case FC_OWNER_COMMON:
        if (method==FC_OWNER_RELEASE) svc_squad_release(f);
        g_eax=MEM32(f+32);
        g_edx=MEM32(f+28);
        ACTORSVC_INVOKE(f,0x4261bc,FC_ENTRY(fc_guest_animated_actor_method),g_ecx,g_ebx,g_edx,g_eax);
        break;
    case FC_OWNER_TICK:
        svc_squad_tick(f);
        svc_squad_propagate(f,SQUAD_PROPAGATE);
        return;
    case FC_OWNER_DAMAGE:
        g_edx=MEM32(f+32);
        g_eax=MEM32(f+28);
        g_esi=MEM32(f+24);
        ACTORSVC_INVOKE(f,0x4261d9,FC_ENTRY(fc_guest_animated_actor_method),g_ecx,g_esi,g_eax,g_edx);
        svc_squad_propagate(f,SQUAD_PROPAGATE);
        return;
    }
    fc_frame_return(f+16);
}

/* A Dreadnought in Precinct Assault and the objective turrets in
   Hell's Gate both use class 28. The template supplies the parts. */
void fc_guest_multi_part_owner_method(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    fc_frame_save(sp);
    g_ebx=MEM32(sp+8);
    g_eax=g_ecx-1;
    player_sub(g_eax,13);
    if (g_eax<=13) FC_SWITCH(0x426260+4*g_eax);
    svc_squad(sp-16,fc_part_owner_action(g_ecx));
}

void fc_guest_resume_multi_part_owner_method_0(void) { svc_squad(g_esp,FC_OWNER_SIZE); }
void fc_guest_resume_multi_part_owner_method_1(void) { svc_squad(g_esp,FC_OWNER_INIT); }
void fc_guest_resume_multi_part_owner_method_2(void) { svc_squad(g_esp,FC_OWNER_DRAW); }
void fc_guest_resume_multi_part_owner_method_3(void) { svc_squad(g_esp,FC_OWNER_TICK); }
void fc_guest_resume_multi_part_owner_method_4(void) { svc_squad(g_esp,FC_OWNER_RELEASE); }
void fc_guest_resume_multi_part_owner_method_5(void) { svc_squad(g_esp,FC_OWNER_COMMON); }
void fc_guest_resume_multi_part_owner_method_6(void) { svc_squad(g_esp,FC_OWNER_DAMAGE); }
void fc_guest_resume_multi_part_owner_method_7(void) { svc_squad_propagate(g_esp,SQUAD_PROPAGATE); }
void fc_guest_resume_multi_part_owner_method_8(void) { svc_squad_propagate(g_esp,SQUAD_READ); }
void fc_guest_resume_multi_part_owner_method_9(void) { svc_squad_propagate(g_esp,SQUAD_STORE); }
void fc_guest_resume_multi_part_owner_method_10(void) { svc_squad_propagate(g_esp,SQUAD_NEXT); }

#include "gameplay/combat/rewrite_force_layout.h"
void fc_guest_force_field_method(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    switch (g_ecx) {
    case FC_ACTOR_SIZE_METHOD:
        /* The two decrement tests preserve incoming carry. */
        player_flags(FK_DEC,1,1,g_flag_cf);
        g_eax=PC_FORCE_BYTES;
        break;
    case FC_ACTOR_INIT_METHOD:
        player_flags(FK_DEC,1,1,g_flag_cf);
        g_eax=MEM32(sp+16);
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x426610,FC_ENTRY(fc_guest_forceinit),FC_ACTOR_INIT_METHOD,g_edx,g_ecx,g_eax);
        player_test(g_eax=0);
        break;
    case FC_ACTOR_TICK_METHOD:
        player_sub(4,4);
        g_eax=0;
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x4265f4,FC_ENTRY(fc_guest_forceupdate),g_edx,g_ecx);
        player_test(g_eax=0);
        break;
    default:
        player_sub(g_ecx-2,4);
        g_edx=MEM32(sp+12);
        g_eax=MEM32(sp+8);
        ACTORSVC_INVOKE(sp,0x4265e1,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_eax,g_edx,MEM32(sp+16));
        break;
    }
    g_esp=sp+4;
}

/* The command clears X and Y even when the enable bit is unchanged.
   Initialization clears Z too, as does the clock when it turns on. */
static void svc_clear_force_history(uint32_t actor,int include_z) {
    for (unsigned i=0;i<PC_FORCE_VECTORS;i++) {
        uint32_t vector=pc_force_history(actor,i);
        actorsvc_store(vector,0);
        actorsvc_store(vector+4,0);
        if (include_z) actorsvc_store(vector+8,0);
    }
    g_eax=actor+PC_FORCE_ON_TIME;
    g_ecx=0;
    player_flags(FK_DEC,1,1,g_eax<PC_FORCE_VECTOR_BYTES);
}

static void svc_force_profile(uint32_t actor,uint32_t source) {
    actorsvc_store16(actor+PC_FORCE_RADIUS,actorsvc_half(source+PC_FORCE_DEF_RADIUS));
    int16_t gain=(int16_t)actorsvc_half(source+PC_FORCE_DEF_GAIN);
    actorsvc_store16(actor+PC_FORCE_GAIN,fc_force_gain(gain));
    for (unsigned i=0;i<2;i++) {
        int16_t period=(int16_t)actorsvc_half(source+PC_FORCE_DEF_PERIODS+2*i);
        actorsvc_store16(actor+PC_FORCE_ON_TIME+2*i,fc_force_period(period));
    }
    actorsvc_store8(actor+PC_FORCE_CURVE,actorsvc_byte(source+PC_FORCE_DEF_CURVE));
    actorsvc_store8(actor+PC_FORCE_SHAPE,actorsvc_byte(source+PC_FORCE_DEF_SHAPE));
    actorsvc_store8(actor+PC_FORCE_FLAGS,actorsvc_byte(source+PC_FORCE_DEF_FLAGS));
    uint32_t on_time=actorsvc_half(actor+PC_FORCE_ON_TIME);
    actorsvc_store16(actor+PC_FORCE_TIMER,on_time);
    int alternating=on_time && actorsvc_half(actor+PC_FORCE_OFF_TIME);
    /* Start in the on interval. Preserve all authored bits, including
       an explicitly set alternate bit when either period is zero. */
    uint32_t flags=actorsvc_byte(actor+PC_FORCE_FLAGS)|PC_FORCE_ON;
    if (alternating) flags|=PC_FORCE_ALTERNATE;
    actorsvc_store8(actor+PC_FORCE_FLAGS,flags);
    svc_clear_force_history(actor,1);
    /* A zero radius is outside the original descriptor contract. Retain
       the existing preview fallback in that case. */
    g_ecx=actorsvc_i16(actor+PC_FORCE_RADIUS);
    int32_t radius=(int32_t)g_ecx;
    g_eax=radius?(uint32_t)(0x10000000/radius):0;
    g_edx=radius?(uint32_t)(0x10000000%radius):0;
    g_edx=fc_frame_low8(g_edx,actorsvc_byte(actor+PC_ACTOR_CHANNEL));
    actorsvc_store8(actor+PC_ACTOR_CHANNEL,0);
    actorsvc_store8(actor+PC_FORCE_CHANNEL,g_edx);
    actorsvc_store(actor+PC_FORCE_SCALE,g_eax);
}

void fc_guest_forceinit(void) {
    uint32_t sp=g_esp,f=sp-16;
    g_eax=MEM32(sp+16);
    g_ecx=MEM32(sp+4);
    fc_frame_save(sp);
    g_ebx=MEM32(sp+12);
    g_esi=MEM32(sp+8);
    ACTORSVC_INVOKE(f,0x426648,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_esi,g_ebx,g_eax);
    g_edi=actorsvc_word(g_ebx+PC_FORCE_DEFINITION);
    g_ebp=g_esi+PC_ACTOR_X;
    ACTORSVC_INVOKE(f,0x426659,FC_ENTRY(fc_guest_floorshift),g_ebp,UINT32_MAX);
    actorsvc_store(g_esi+PC_ACTOR_CENTER_Y,g_eax);
    actorsvc_store(g_esi+PC_ACTOR_Y,g_eax);
    uint32_t bundle=actorsvc_word(g_ebx+PC_FORCE_BUNDLE);
    g_ecx=g_esi+PC_FORCE_ROUTE;
    g_eax=actorsvc_word(bundle+PC_FORCE_BUNDLE_GRAPH);
    g_edx=g_edi+PC_FORCE_DEF_ROUTE;
    ACTORSVC_INVOKE(f,0x42667b,FC_ENTRY(fc_guest_routestart),g_edx,g_ecx,g_eax,g_esi,g_ebp);
    g_edx=actorsvc_word(g_esi+PC_ACTOR_FLAGS)&0x7fffffff;
    actorsvc_store(g_esi+PC_ACTOR_FLAGS,g_edx);
    g_eax=actorsvc_word(g_ebx+PC_FORCE_BUNDLE);
    g_ebx=0;
    if (!actorsvc_word(g_eax+PC_FORCE_BUNDLE_GRAPH)) {
        player_sub(0,0);
        ACTORSVC_INVOKE(f,0x42669c,FC_ENTRY(fc_guest_floorshift),g_ebp,UINT32_MAX);
        uint32_t offset=actorsvc_i16(g_edi+PC_FORCE_DEF_HEIGHT)<<4;
        actorsvc_store(g_esi+PC_ACTOR_Y,g_eax+offset);
    }
    svc_force_profile(g_esi,g_edi);
    fc_frame_return(sp);
}

#include "gameplay/scripts/native_messages.h"
#include "gameplay/scripts/rewrite_message_layout.h"

/* Revisit the same slot after removal. A later enable command can
   override an earlier one before this tick advances the clock. */
void fc_guest_forcecommands(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_esi=MEM32(sp+4);
    g_ebx=g_ebp=0;
    g_edi=g_ecx=pc_inbox_slot(g_esi,0);
    for (;;) {
        g_eax=actorsvc_byte(g_edi);
        player_sub(g_eax,0);
        if (!g_eax) break;
        g_ecx=actorsvc_byte(g_edi+PC_MESSAGE_ARGUMENT);
        if (g_eax==PC_FORCE_ENABLE_COMMAND) {
            uint32_t flags=actorsvc_byte(g_esi+PC_FORCE_FLAGS);
            flags&=~(uint32_t)PC_FORCE_ENABLED;
            if (g_ecx) flags|=PC_FORCE_ENABLED;
            actorsvc_store8(g_esi+PC_FORCE_FLAGS,flags);
            svc_clear_force_history(g_esi,0);
            ACTORSVC_INVOKE(f,0x426d38,FC_ENTRY(fc_guest_remove_pair),g_esi,g_ebp);
        } else {
            g_ebp++;
            g_edi+=PC_MESSAGE_BYTES;
        }
        player_sub(g_ebp,FC_INBOX_SIZE);
        if (g_ebp>=FC_INBOX_SIZE) break;
    }
    fc_frame_return(sp);
}

#include "gameplay/scripts/rewrite_byte_command.h"
enum { CENTER_PRESET_COMMAND=115 };

static void svc_center_set_preset(uint32_t slot) {
    actorsvc_store8(g_ebx+PC_CENTER_PRESET,g_eax);
    actorsvc_call(0x42659d,FC_ENTRY(fc_guest_remove_pair),slot,2);
}

void fc_guest_centercommands(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(sp-8)=g_esi;
    g_esi=pc_inbox_slot(g_ebx,0);
    MEM32(sp-12)=g_edi;
    pc_consume_byte_command(sp,CENTER_PRESET_COMMAND,actorsvc_byte,svc_center_set_preset);
}

enum SvcCenter {
    CENTER_SIZE,CENTER_INIT,CENTER_CLAIM,CENTER_FREE,CENTER_EMPTY,
    CENTER_COMMON,CENTER_TICK,CENTER_UPDATE
};

static void svc_center_position(uint32_t f,int opening) {
    if (g_eax) {
        uint32_t index=actorsvc_i16(g_esi+0x70);
        g_eax=actorsvc_word(g_eax+0x34);
        player_shift(index<<4,(index>>28)&1);
        g_ecx=g_eax+8+(index<<4);
        g_edx=g_esi+0x2c;
        ACTORSVC_INVOKE(f,opening?0x426437:0x4264ee,FC_ENTRY(fc_guest_model_point),g_edx,g_ecx,g_esi+0x5c);
    } else if (opening) {
        g_ecx=actorsvc_word(g_ebx);
        g_edx=actorsvc_word(g_ebx+4);
        g_eax=g_esi+0x5c;
        actorsvc_store(g_eax,g_ecx);
        g_ecx=actorsvc_word(g_ebx+8);
        actorsvc_store(g_eax+4,g_edx);
        actorsvc_store(g_eax+8,g_ecx);
    } else {
        g_eax=g_esi+0x50;
        g_ecx=g_esi+0x5c;
        g_edx=actorsvc_word(g_eax);
        actorsvc_store(g_ecx,g_edx);
        g_edx=actorsvc_word(g_eax+4);
        actorsvc_store(g_ecx+4,g_edx);
        g_eax=actorsvc_word(g_eax+8);
        actorsvc_store(g_ecx+8,g_eax);
    }
}

static void svc_center_init(uint32_t f) {
    g_ecx=MEM32(f+28);
    g_edi=MEM32(f+24);
    g_esi=MEM32(f+20);
    ACTORSVC_INVOKE(f,0x4263bf,FC_ENTRY(fc_guest_common_actor_method),g_eax,g_esi,g_edi,g_ecx);
    uint32_t descriptor=actorsvc_word(g_edi+8);
    g_ebx=g_esi+0x50;
    uint32_t first=actorsvc_byte(descriptor+0x38);
    MEM32(f-4)=g_ebx;
    actorsvc_store8(g_esi+PC_CENTER_SETTINGS,first);
    for (unsigned i=1;i<4;i++) actorsvc_store8(g_esi+PC_CENTER_SETTINGS+i,actorsvc_byte(descriptor+0x38+i));
    uint32_t refs=actorsvc_word(g_edi+4);
    MEM32(f-8)=g_esi;
    player_add(descriptor,0x24);
    g_eax=descriptor+0x24;
    g_ecx=actorsvc_word(refs+0x18);
    g_edx=g_esi+0xa0;
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=g_edx;
    MEM32(f-20)=g_eax;
    actorsvc_call(0x426405,FC_ENTRY(fc_guest_routestart),f-24,5);
    g_edx=actorsvc_word(g_esi+0x24)&0x7fffffff;
    g_eax=actorsvc_word(g_esi+0x28);
    actorsvc_store(g_esi+0x24,g_edx);
    svc_center_position(f,1);
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+0xdc));
}

static void svc_center_tick(uint32_t f) {
    g_esi=MEM32(f+20);
    g_eax=fc_frame_low8(g_eax,actorsvc_byte(g_esi+PC_ACTOR_INBOX));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) ACTORSVC_INVOKE(f,0x4264af,FC_ENTRY(fc_guest_centercommands),g_esi);
    g_edx=MEM32(f+24);
    g_eax=g_esi+0xa0;
    ACTORSVC_INVOKE(f,0x4264c4,FC_ENTRY(fc_guest_routebranch),g_eax,g_edx,g_esi);
    if (g_eax) {
        g_eax=actorsvc_word(g_esi+0x28);
        svc_center_position(f,0);
    }
}

static void svc_center(uint32_t f,enum SvcCenter method) {
    switch (method) {
    case CENTER_SIZE: g_eax=0x120; break;
    case CENTER_INIT:
    case CENTER_CLAIM:
        if (method==CENTER_INIT) svc_center_init(f);
        if (!(g_eax&0x40)) actorsvc_store(PC_ACTIVATION_CENTER,g_esi);
        player_test(g_eax=0);
        break;
    case CENTER_FREE:
    case CENTER_COMMON:
        if (method==CENTER_FREE) {
            uint32_t current=actorsvc_word(PC_ACTIVATION_CENTER);
            player_sub(current,g_esi);
            if (current==g_esi) actorsvc_store(PC_ACTIVATION_CENTER,0);
        }
        g_ecx=MEM32(f+28);
        g_edx=MEM32(f+24);
        ACTORSVC_INVOKE(f,0x42647b,FC_ENTRY(fc_guest_common_actor_method),g_eax,g_esi,g_edx,g_ecx);
        break;
    case CENTER_EMPTY: player_test(g_eax=0); break;
    case CENTER_TICK:
    case CENTER_UPDATE: {
        if (method==CENTER_TICK) svc_center_tick(f);
        uint32_t owner=actorsvc_word(PC_ACTIVATION_CENTER);
        int dormant=actorsvc_byte(g_esi+0xdc)&0x40;
        if (owner==g_esi) {
            if (dormant) actorsvc_store(PC_ACTIVATION_CENTER,0);
        } else if (!dormant) actorsvc_store(PC_ACTIVATION_CENTER,g_esi);
        player_test(g_eax=0);
        break;
    }
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=f+16;
}

void fc_guest_activation_center_method(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+8);
    g_ecx=g_eax-1;
    MEM32(sp-12)=g_edi;
    FcCenterRoute route=fc_center_route(g_eax);
    if (route.selector!=FC_CENTER_UNCLASSIFIED) {
        player_test(0);
        FC_CLASSIFIER(0x42655c+g_ecx);
        g_edx=route.selector;
        FC_SWITCH(0x42653c+4*g_edx);
    } else player_sub(g_ecx,13);
    switch (route.action) {
    case FC_CENTER_SIZE:    svc_center(sp-12,CENTER_SIZE); break;
    case FC_CENTER_INIT:    svc_center(sp-12,CENTER_INIT); break;
    case FC_CENTER_EMPTY:   svc_center(sp-12,CENTER_EMPTY); break;
    case FC_CENTER_RELEASE: svc_center(sp-12,CENTER_FREE); break;
    case FC_CENTER_TICK:    svc_center(sp-12,CENTER_TICK); break;
    case FC_CENTER_COMMON:  svc_center(sp-12,CENTER_COMMON); break;
    }
}

void fc_guest_resume_activation_center_method_0(void) { svc_center(g_esp,CENTER_SIZE); }
void fc_guest_resume_activation_center_method_1(void) { svc_center(g_esp,CENTER_INIT); }
void fc_guest_resume_activation_center_method_2(void) { svc_center(g_esp,CENTER_CLAIM); }
void fc_guest_resume_activation_center_method_3(void) { svc_center(g_esp,CENTER_FREE); }
void fc_guest_resume_activation_center_method_4(void) { svc_center(g_esp,CENTER_EMPTY); }
void fc_guest_resume_activation_center_method_5(void) { svc_center(g_esp,CENTER_COMMON); }
void fc_guest_resume_activation_center_method_6(void) { svc_center(g_esp,CENTER_TICK); }
void fc_guest_resume_activation_center_method_7(void) { svc_center(g_esp,CENTER_UPDATE); }
