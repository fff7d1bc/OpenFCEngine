/* Actor state snapshots, support removal and death requests. */
#include "native_compound.h"
#include "gameplay/combat/native_combat.h"
#include "native_actorsvc.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/weapons/native_projectile.h"
#include "actor_callbacks.h"
#include "actor_dispatch_rules.h"
#include "rewrite_component_layout.h"
#include "gameplay/ai/rewrite_capture_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "rewrite_moving_platform_layout.h"
#include "rewrite_behavior_frame.h"
#include "core/abi/rewrite_transfer.h"

static void compound_snapshot(int reset) {
    uint32_t p=g_eax=MEM32(g_esp+4);
    if (reset) {
        uint32_t value=behavior_half(p+0x158);
        uint32_t old=behavior_half(p+0x10c);
        player_flags(FK_NARROW(FK_CMP,16),old<<16,value<<16,old<value);
        if (old!=value) behavior_store16(p+0x10c,value);
    }
    g_ecx=behavior_lo(g_ecx,behavior_half(p+0x10c));
    behavior_store16(p+0x10e,g_ecx);
    g_esp+=4;
}
void fc_guest_resetpair(void) { compound_snapshot(1); }
void fc_guest_holdpair(void) { compound_snapshot(0); }

void fc_guest_floorunlink(void) {
    const uint32_t count=PC_PLATFORM_SUPPORT_COUNT,list=PC_PLATFORM_SUPPORT_LIST;
    uint32_t p=MEM32(g_esp+4);
    MEM32(g_esp-4)=g_esi;
    g_edx=behavior_word(count);
    g_eax=0;
    player_test(g_edx);
    if ((int32_t)g_edx>0) {
        for (g_ecx=list;(int32_t)g_eax<(int32_t)g_edx;g_ecx+=PC_PLATFORM_SUPPORT_BYTES) {
            if (behavior_word(g_ecx)==p) {
                uint32_t last=--g_edx;
                player_sub(g_eax,last);
                behavior_store(count,last);
                /* A moved pair keeps its support value. At the tail
                 * only the owner is cleared. */
                if (g_eax<last) {
                    g_ecx=behavior_word(list+PC_PLATFORM_SUPPORT_BYTES*last);
                    behavior_store(list+PC_PLATFORM_SUPPORT_BYTES*g_eax,g_ecx);
                    g_edx=behavior_word(list+PC_PLATFORM_SUPPORT_BYTES*last+PC_PLATFORM_SUPPORT_MATERIAL);
                    behavior_store(list+PC_PLATFORM_SUPPORT_BYTES*g_eax+PC_PLATFORM_SUPPORT_MATERIAL,g_edx);
                } else behavior_store(g_ecx,0);
                break;
            }
            player_sub(++g_eax,g_edx);
        }
    }
    g_esp+=4;
}

/* A projectile supplies a direction and contact damage. The caller
   prepares the partial override even when emission is disabled. */
static void compound_effect(uint32_t sp) {
    uint32_t source=g_eax;
    g_ecx=0;
    if (source && behavior_byte(source+PC_ACTOR_CLASS)==FC_CLASS_SHOT) {
        uint32_t request=sp-76;
        uint32_t x=behavior_word(source+PC_FLIGHT_DIRECTION);
        MEM8(request+73)=2;
        MEM32(request+4)=x;
        MEM32(request+8)=behavior_word(source+PC_FLIGHT_DIRECTION+4);
        uint32_t z=behavior_word(source+PC_FLIGHT_DIRECTION+8);
        uint32_t damage=behavior_half(source+PC_ACTOR_CONTACT_DAMAGE);
        MEM32(request+12)=z;
        MEM16(request+64)=damage;
        g_ecx=request;
    }
    if (!MEM8(sp+12)) return;
    uint8_t kind=(uint8_t)behavior_byte(g_esi+PC_ACTOR_DAMAGE_KIND);
    fc_frame_test8(kind>>3,0x1e);
    /* The channel mask replaces the low word of the source pointer. */
    g_eax=behavior_lo(source,fc_impact_damage_mask(kind));
    BEHAVIOR_INVOKE(sp-80,0x41a353,FC_ENTRY(fc_guest_impactrequest),g_edx,g_esi,g_ecx,g_eax,FC_IMPACT_VARIANT_MODE);
}

void fc_guest_actorend(void) {
    uint32_t sp=g_esp,frame=sp-80;
    MEM32(frame)=g_esi;
    g_esi=MEM32(sp+4);
    FcActorEnd end=fc_actor_end(behavior_word(g_esi+PC_ACTOR_FLAGS));
    g_eax=0;
    if (end.start) {
        /* Commit the guard before any callback can request another end. */
        uint32_t tagged=g_ecx=behavior_word(g_esi+PC_ACTOR_KILLER);
        behavior_store(g_esi+PC_ACTOR_FLAGS,end.flags);
        FcKillerLookup killer=fc_killer_lookup(tagged);
        if (killer.lookup) {
            g_ecx=killer.identity;
            player_flags(FK_TEST,tagged,FC_SOURCE_MASK,0);
            BEHAVIOR_INVOKE(frame,0x41a2f4,FC_ENTRY(fc_guest_find_actor_by_id),g_ecx);
        }
        g_edx=behavior_al(g_edx,behavior_byte(g_esi+PC_IMPACT_SELECTOR));
        if ((uint8_t)g_edx) compound_effect(sp);
        /* Each request can change the next decision. */
        g_eax=behavior_word(g_esi+PC_ACTOR_REMAINS);
        player_test(g_eax);
        if (g_eax) BEHAVIOR_INVOKE(frame,0x41a363,FC_ENTRY(fc_guest_actorremains),g_esi);
        g_eax=behavior_al(g_eax,MEM8(sp+8));
        if ((uint8_t)g_eax) {
            fc_frame_test_value8(g_eax);
            BEHAVIOR_INVOKE(frame,0x41a374,FC_ENTRY(fc_guest_retireactor),g_esi);
        }
        g_eax=1;
    }
    player_add(sp-76,76);
    g_esi=MEM32(frame);
    g_esp=sp+4;
}

/* Class 26 actor offsets in bytes. Setup copies the mode and clip indices
 * from the profile. See rewrite_setupsvc.c and rewrite_travel.c. */
enum {
    PC_PATROL_SPEED=132, PC_PATROL_CADENCE=160,
    PC_PATROL_ANIMATION=200, PC_PATROL_FRAME=PC_PATROL_ANIMATION+PC_ANIM_FRAME,
    PC_PATROL_REQUESTED_CLIP=350, PC_PATROL_MODE=351, PC_PATROL_FLAGS=352,
    PC_PATROL_ACTION=354, PC_PATROL_ATTACK_CLIP=356, PC_PATROL_SLOW_CLIP=357,
    PC_PATROL_FAST_CLIP=358, PC_PATROL_TURN_CLIP=359
};

static void policy_finish(uint32_t sp,int accepted) {
    if (!accepted) player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    g_eax=behavior_al(g_eax,accepted);
    behavior_return(sp);
}

static void policy_release(uint32_t sp) {
    uint32_t actor=g_ebx;
    uint32_t policy=behavior_byte(actor+PC_PATROL_FLAGS);
    behavior_store8(actor+PC_PATROL_MODE,0);
    if (!(policy&1)) behavior_store16(actor+0x10c,fc_patrol_limit(behavior_half(actor+0x158)));
    uint32_t limit=behavior_half(actor+0x10c);
    if ((int16_t)behavior_half(actor+0x10e)>(int16_t)limit) behavior_store16(actor+0x10e,limit);
    uint32_t movement=behavior_word(actor+0x118);
    g_eax=fc_patrol_command(movement,0);
    player_flags(FK_TEST,movement,0xf0ffffff,0);
    behavior_store(actor+0x118,g_eax);
    policy_finish(sp,1);
}

static void policy_pursue(uint32_t sp) {
    uint32_t actor=g_ebx,mode=g_ecx&255;
    g_edx=MEM32(sp+12);
    if (!g_edx || mode==2 || (int16_t)behavior_half(actor+PC_ACTOR_HEALTH)<5) {
        policy_finish(sp,0);
        return;
    }
    g_eax=behavior_word(actor+0xb8);
    if (!g_eax || (g_eax!=g_edx && mode!=1)) {
        behavior_store(actor+0xb8,g_edx);
        behavior_store(actor+0xbc,behavior_word(g_edx+8));
        g_ecx=behavior_word(actor+0x118);
        uint32_t upper=g_ecx>>24;
        g_eax=upper&15;
        if (fc_patrol_redirect(g_eax)) {
            g_ecx=fc_patrol_command(g_ecx,2);
            behavior_store(actor+0x118,g_ecx);
            uint32_t id=behavior_lo(g_edx,behavior_half(g_edx+20));
            g_edx=id&0x7fff;
            player_flags(FK_TEST,id,0x7fff,0);
            behavior_store16(actor+0x11e,g_edx);
        } else if (g_eax<=8) player_sub(g_eax,8);
        else player_sub(g_eax,14);
    } else if (g_eax==g_edx) player_sub(g_eax,g_edx);
    else player_flags(FK_NARROW(FK_CMP,24),mode<<24,1u<<24,mode<1);
    MEM32(sp-20)=actor;
    behavior_store8(actor+PC_PATROL_MODE,1);
    behavior_call(0x41b5ed,FC_ENTRY(fc_guest_resetpair),sp-24,1);
    policy_finish(sp,1);
}

static void policy_refuge(uint32_t sp,int start) {
    /* The search runs backwards, so equal costs keep the higher slot.
     * Entry 1 restores the reference after a candidate has used EDX.
     * Entry 2 starts with both live pointers already prepared. */
    if (!start) {
        uint32_t origin=behavior_i16(g_ebx+0x120);
        uint32_t map=behavior_word(g_ebx+0xdc);
        g_eax=origin*3;
        MEM32(sp+4)=0x7fff0000;
        g_ebp=behavior_i16(map+2)-1;
        g_edx=map+4+origin*12;
        MEM32(sp+8)=~0u;
        MEM32(sp+12)=g_edx;
        g_edi=map+4+g_ebp*12;
        g_ecx=g_ebp*3;
    }
    while ((int32_t)g_ebp>=0) {
        if (start==1) g_edx=MEM32(sp+12);
        g_eax=behavior_al(g_eax,behavior_byte(g_edi));
        if ((g_eax&3)==1) {
            uint32_t x=behavior_i16(g_edx+6);
            uint32_t tx=behavior_i16(g_edi+6);
            uint32_t z=behavior_i16(g_edx+10);
            uint32_t tz=behavior_i16(g_edi+10);
            g_esi=(uint32_t)-((int32_t)tx<(int32_t)x);
            g_edx=(uint32_t)-((int32_t)tz<(int32_t)z);
            g_eax=fc_patrol_cost(x,z,tx,tz);
            if ((int32_t)g_eax<(int32_t)MEM32(sp+4)) {
                MEM32(sp+4)=g_eax;
                MEM32(sp+8)=g_ebp;
            }
        }
        --g_ebp;
        g_edi-=12;
        start=1;
    }
    g_ecx=MEM32(sp+8);
    if ((int32_t)g_ecx<0) {
        policy_finish(sp,0);
        return;
    }
    g_eax=fc_patrol_command(behavior_word(g_ebx+0x118),6);
    MEM32(sp-20)=g_ebx;
    behavior_store16(g_ebx+0x11e,g_ecx);
    player_test(g_eax);
    behavior_store8(g_ebx+PC_PATROL_MODE,6);
    behavior_store(g_ebx+0x118,g_eax);
    behavior_call(0x41b6bf,FC_ENTRY(fc_guest_resetpair),sp-24,1);
    policy_finish(sp,1);
}

static void policy_burst(uint32_t sp) {
    MEM32(sp-20)=58;
    MEM32(sp-24)=g_ebx;
    behavior_store8(g_ebx+PC_PATROL_MODE,7);
    behavior_call(0x41b6d8,FC_ENTRY(fc_guest_modelrequest),sp-28,0);
    uint32_t flags=behavior_word(g_ebx+36)|1;
    g_ecx=behavior_al(g_ecx,fc_impact_damage_mask(behavior_byte(g_ebx+PC_ACTOR_DAMAGE_KIND)));
    g_eax=behavior_al(g_eax,behavior_byte(g_ebx+32));
    behavior_store(g_ebx+36,flags);
    player_flags(FK_NARROW(FK_TEST,16),0,0,0);
    g_edx=behavior_lo(flags,g_ecx&255);
    MEM32(sp-20)=0;
    MEM32(sp-24)=g_edx;
    MEM32(sp-28)=0;
    MEM32(sp-32)=g_ebx;
    MEM32(sp-36)=g_eax;
    behavior_call(0x41b701,FC_ENTRY(fc_guest_impactrequest),sp-40,5);
    policy_finish(sp,1);
}

static void policy_stop(uint32_t sp) {
    behavior_store16(g_ebx+0x10e,0);
    policy_finish(sp,1);
}

void fc_guest_patrolpolicy(void) {
    uint32_t sp=g_esp;
    behavior_save(sp);
    g_ebx=MEM32(sp+4);
    uint32_t mode=behavior_byte(g_ebx+PC_PATROL_MODE);
    g_ecx=behavior_al(g_ecx,mode);
    if (mode==7 || mode==8) {
        policy_finish(sp,0);
        return;
    }
    uint32_t command=g_eax=MEM32(sp+8);
    player_sub(command,7);
    if (command<=7) FC_SWITCH(0x41b718+4*command);
    switch (command) {
    case 0:policy_release(sp);break;
    case 1:policy_pursue(sp);break;
    case 5:policy_stop(sp);break;
    case 6:policy_refuge(sp,0);break;
    case 7:policy_burst(sp);break;
    default:policy_finish(sp,1);break;
    }
}
void fc_guest_resume_patrolpolicy_0(void) { policy_release(g_esp+16); }
void fc_guest_resume_patrolpolicy_1(void) { policy_pursue(g_esp+16); }
void fc_guest_resume_patrolpolicy_2(void) { policy_stop(g_esp+16); }
void fc_guest_resume_patrolpolicy_3(void) { policy_refuge(g_esp+16,0); }
void fc_guest_resume_patrolpolicy_4(void) { policy_refuge(g_esp+16,1); }
void fc_guest_resume_patrolpolicy_5(void) { policy_refuge(g_esp+16,2); }
void fc_guest_resume_patrolpolicy_6(void) { policy_burst(g_esp+16); }
void fc_guest_resume_patrolpolicy_7(void) { policy_finish(g_esp+16,1); }

void fc_guest_patrolqueue(void) {
    uint32_t sp=g_esp;
    behavior_save(sp);
    g_esi=MEM32(sp+4);
    g_edi=g_esi+12;
    g_ebp=0;
    for (;;) {
        g_ecx=behavior_byte(g_edi);
        player_test(g_ecx);
        if (!g_ecx) break;
        g_ebx=behavior_al(g_ebx,254);
        uint32_t command=g_ecx;
        player_sub(command,90);
        g_ecx-=90;
        g_eax=behavior_byte(g_edi+1);
        if (command==90) {
            MEM32(sp-20)=0;
            MEM32(sp-24)=g_eax;
            MEM32(sp-28)=g_esi;
            behavior_store8(g_esi+PC_PATROL_MODE,g_eax);
            behavior_call(0x41b79a,FC_ENTRY(fc_guest_patrolpolicy),sp-32,3);
        } else {
            --g_ecx;
            if (command!=91) {
                ++g_ebp;
                g_edi+=2;
                player_sub(g_ebp,4);
                if (g_ebp==4) break;
                continue;
            }
            uint32_t policy=behavior_byte(g_esi+PC_PATROL_FLAGS);
            if (g_eax) {
                player_flags(FK_NARROW(FK_TEST,24),policy<<24,254u<<24,0);
                behavior_store8(g_esi+PC_PATROL_FLAGS,policy&254);
            } else {
                g_edx=behavior_al(g_edx,policy|254);
                MEM32(sp-20)=g_esi;
                player_flags(FK_NARROW(FK_TEST,24),g_edx<<24,g_edx<<24,0);
                behavior_store8(g_esi+PC_PATROL_FLAGS,g_edx);
                behavior_call(0x41b786,FC_ENTRY(fc_guest_resetpair),sp-24,1);
            }
        }
        /* The compacting queue brings the next pair into this slot. */
        MEM32(sp-20)=g_ebp;
        MEM32(sp-24)=g_esi;
        behavior_call(0x41b7a4,FC_ENTRY(fc_guest_remove_pair),sp-28,2);
    }
    behavior_return(sp);
}

void fc_guest_patrolhit(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    uint32_t x=behavior_word(g_eax+PC_ACTOR_BOUND_CENTER);
    uint32_t z=behavior_word(g_eax+PC_ACTOR_BOUND_CENTER+8);
    MEM32(sp-12)=x-behavior_word(g_esi+PC_ACTOR_BOUND_CENTER);
    g_ecx=behavior_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    player_sub(z,g_ecx);
    MEM32(sp-16)=g_edx=z-g_ecx;
    behavior_call(0x41b8da,FC_ENTRY(fc_guest_heading),sp-20,2);
    g_edx=behavior_i16(g_esi+0x15c);
    g_eax=(g_eax>>12)&4095;
    int difference=(int)g_eax-(int32_t)g_edx;
    g_ecx=(uint32_t)-(difference<0);
    g_edi=difference<0?(uint32_t)-difference:(uint32_t)difference;
    if (g_edi>64) {
        g_ecx=MEM32(sp+12);
        player_sub(g_edi,64);
        MEM32(sp-12)=g_ecx;
        MEM32(sp-16)=g_eax;
        MEM32(sp-20)=g_esi;
        behavior_call(0x41b90c,FC_ENTRY(fc_guest_turnstep),sp-24,3);
    } else {
        g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_PATROL_ATTACK_CLIP));
        g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_PATROL_REQUESTED_CLIP));
        uint32_t a=g_ecx<<24,b=g_eax<<24;
        player_flags(FK_NARROW(FK_CMP,24),a,b,a<b);
        if (a!=b) {
            player_flags(FK_TEST,g_eax,255,0);
            g_eax&=255;
            MEM32(sp-12)=g_eax;
            MEM32(sp-16)=g_esi;
            behavior_call(0x41b92e,FC_ENTRY(fc_guest_modelrequest),sp-20,2);
        }
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void deployment_save(uint32_t sp) {
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esi=MEM32(sp+4);
}

static void deployment_return(uint32_t sp) {
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void deployment_idle(uint32_t sp,unsigned resume) {
    uint32_t actor=g_esi;
    if (resume==1) {
        behavior_call(0x41dc3d,FC_ENTRY(fc_guest_rng_draw_primary),sp-16,0);
        g_ecx=g_edi>>1;
        /* One tick in mode 2 can supply a zero divisor. Keep the
         * compatibility layer's no-op DIV in that case. */
        g_edx=g_ecx?g_eax%g_ecx:0;
        if (g_ecx) g_eax/=g_ecx;
        player_add(g_edi,g_edx);
        g_edi+=g_edx;
    }
    behavior_store16(actor+0xe2,resume==3?g_ebx:g_edi);
    behavior_store(actor+0x84,g_ebx);
    deployment_return(sp);
}

static void deployment_state(uint32_t sp,unsigned state) {
    static const uint32_t sites[]={0x41dc12,0x41db2a,0x41db77,0x41dbc6};
    uint32_t actor=g_esi;
    uint32_t model=behavior_word(actor+0x28);
    if (!state) g_eax=model;
    else if (state==1) g_ecx=model;
    else g_edx=model;
    if (behavior_word(model+16)!=g_ebx) {
        unsigned clip=behavior_byte(actor+0x10c+fc_deployment_clip(state));
        uint32_t setup=actor+0xc8;
        player_test(0);
        if (!state) { g_ecx=clip; g_edx=setup; }
        else if (state==1) { g_edx=clip; g_eax=setup; }
        else { g_eax=clip; g_ecx=setup; }
        MEM32(sp-16)=state==2?1:g_ebx;
        MEM32(sp-20)=1;
        MEM32(sp-24)=clip;
        MEM32(sp-28)=setup;
        behavior_call(sites[state],FC_ENTRY(fc_guest_clip_select),sp-32,4);
    }
    if (state&1) {
        uint32_t speed=behavior_word(actor+0xe8);
        behavior_store8(actor+0xdc,state);
        behavior_store16(actor+0xe2,18000);
        uint32_t trim=(int32_t)speed<0?speed:0;
        if (state==1) g_ecx=trim;
        else g_edx=trim;
        player_sub(speed,trim);
        g_eax=speed-trim;
        behavior_store(actor+0x84,g_eax);
        deployment_return(sp);
        return;
    }
    uint32_t delay=behavior_half(actor+(state?0xe0:0xde));
    g_eax=behavior_lo(g_eax,delay);
    behavior_store8(actor+0xdc,state?state:g_ebx);
    uint32_t limit=g_ebx&65535;
    player_flags(FK_NARROW(FK_CMP,16),delay<<16,limit<<16,delay<limit);
    if ((int16_t)delay<=(int16_t)limit) {
        deployment_idle(sp,3);
        return;
    }
    g_edi=delay;
    uint32_t bits=behavior_byte(actor+0xdd);
    player_flags(FK_NARROW(FK_TEST,24),bits<<24,32u<<24,0);
    if (!state && !(bits&32)) player_sub(g_edi,1);
    deployment_idle(sp,fc_deployment_jitter(state,bits,delay)?1:2);
}

void fc_guest_deploychange(void) {
    uint32_t sp=g_esp;
    deployment_save(sp);
    uint32_t target=g_edx=MEM32(sp+8);
    uint32_t old=g_ecx=behavior_byte(g_esi+0xdc);
    g_eax=behavior_al(g_eax,old);
    player_sub(old,target);
    if (old!=target) {
        g_ebx=0;
        uint32_t bits=g_ecx=behavior_byte(g_esi+0xdd);
        if ((bits&2) && (!old || !target)) {
            uint32_t flags=behavior_word(g_esi+36);
            g_edi=target?flags&~129u:flags|129;
            behavior_store(g_esi+36,g_edi);
        }
        if (old==2 && (bits&20)) {
            g_ecx=g_esi+0x78;
            for (unsigned i=0;i<3;i++) {
                uint32_t p=behavior_word(g_esi+0x100+4*i);
                if (i==2) g_eax=p;
                else g_edi=p;
                behavior_store(g_ecx+4*i,p);
            }
        }
        player_sub(target,3);
        if (target<=3) {
            FC_SWITCH(0x41dc70+4*target);
            deployment_state(sp,target);
            return;
        }
    }
    deployment_return(sp);
}

void fc_guest_resume_deploychange_0(void) { deployment_state(g_esp+12,1); }
void fc_guest_resume_deploychange_1(void) { deployment_state(g_esp+12,2); }
void fc_guest_resume_deploychange_2(void) { deployment_state(g_esp+12,3); }
void fc_guest_resume_deploychange_3(void) { deployment_state(g_esp+12,0); }
void fc_guest_resume_deploychange_4(void) { deployment_idle(g_esp+12,1); }
void fc_guest_resume_deploychange_5(void) { deployment_idle(g_esp+12,2); }
void fc_guest_resume_deploychange_6(void) { deployment_idle(g_esp+12,3); }
void fc_guest_resume_deploychange_7(void) { deployment_return(g_esp+12); }

void fc_guest_deployqueue(void) {
    uint32_t sp=g_esp;
    deployment_save(sp);
    g_ebx=0;
    g_eax=g_edi=g_esi+12;
    for (;;) {
        g_ecx=behavior_byte(g_edi);
        player_test(g_ecx);
        if (!g_ecx) break;
        unsigned command=g_ecx;
        g_ecx-=85;
        unsigned value=g_eax=behavior_byte(g_edi+1);
        if (command==85) {
            g_eax=behavior_byte(g_esi+0xdc);
            int next=fc_deployment_request(value,g_eax);
            if (!g_eax) player_flags(FK_NARROW(FK_TEST,24),0,0,0);
            else {
                uint32_t bound=value?3:2;
                player_flags(FK_NARROW(FK_CMP,24),g_eax<<24,bound<<24,g_eax<bound);
            }
            if (next) {
                MEM32(sp-16)=next;
                MEM32(sp-20)=g_esi;
                behavior_call(0x41dcd5,FC_ENTRY(fc_guest_deploychange),sp-24,2);
            }
        } else if (command==86) {
            player_flags(FK_DEC,g_ecx,1,0);
            --g_ecx;
            behavior_store8(g_esi+0xe6,value);
        } else {
            --g_ecx;
            ++g_ebx;
            g_edi+=2;
            player_sub(g_ebx,4);
            if (g_ebx==4) break;
            continue;
        }
        MEM32(sp-16)=g_ebx;
        MEM32(sp-20)=g_esi;
        behavior_call(0x41dcdf,FC_ENTRY(fc_guest_remove_pair),sp-24,2);
    }
    deployment_return(sp);
}

/* Some map objects allocate a controller and one or two child actors.
 * The factory consults a temporary descriptor. Restore the fields
 * before applying the common position and animation setup. */
static void component_extra(uint32_t sp) {
    uint32_t owner=g_esi,descriptor=g_edi;
    g_edx=behavior_lo(g_edx,behavior_half(descriptor+0x42));
    MEM32(sp-60)=g_ebp;
    g_ebx=behavior_i16(descriptor+PC_COMPONENT_DEF_YAW);
    behavior_store16(descriptor+PC_COMPONENT_DEF_YAW,g_edx);
    uint32_t refs=g_eax=behavior_word(g_ebp+4);
    g_ecx=behavior_word(refs+36);
    g_edx=behavior_word(refs+40);
    behavior_store(refs+4,g_ecx);
    g_ecx=behavior_word(refs+44);
    behavior_store(refs+8,g_edx);
    g_edx=behavior_word(refs+48);
    behavior_store(refs+12,g_ecx);
    behavior_store(refs+16,g_edx);
    /* Class 33 reuses the owner's request (g_ebp) for the extra actor.
       Class 6 keeps the aiming handler and skips component_links,
       ending this branch of creation. */
    behavior_store8(descriptor+PC_COMPONENT_DEF_CLASS,6);
    behavior_call(0x41c106,FC_ENTRY(fc_guest_createactor),sp-64,1);
    behavior_store(owner+PC_COMPONENT_EXTRA,g_eax);
    behavior_store16(descriptor+PC_COMPONENT_DEF_YAW,g_ebx);
    behavior_store8(descriptor+PC_COMPONENT_DEF_CLASS,33);
    behavior_store(behavior_word(owner+PC_COMPONENT_EXTRA)+PC_COMPONENT_EXTRA,owner);
    g_ecx=behavior_word(owner+PC_COMPONENT_EXTRA);
    g_edx=behavior_word(owner+PC_COMPONENT_LINK);
    behavior_store(g_ecx+PC_COMPONENT_LINK,g_edx);
    uint32_t link=behavior_word(owner+PC_COMPONENT_EXTRA);
    g_ebx=behavior_word(link+PC_ACTOR_FLAGS)|0x800000;
    behavior_store(link+PC_ACTOR_FLAGS,g_ebx);
    g_eax=behavior_word(owner+PC_COMPONENT_EXTRA)+PC_ACTOR_X;
    uint32_t base=behavior_word(owner+PC_COMPONENT_LINK);
    player_add(base,PC_ACTOR_MODEL);
    g_ecx=base+PC_ACTOR_MODEL;
    MEM32(sp-60)=g_eax;
    MEM32(sp-64)=1;
    MEM32(sp-68)=g_ecx;
    behavior_call(0x41c162,FC_ENTRY(fc_guest_frame_socket),sp-72,3);
    link=behavior_word(owner+PC_COMPONENT_EXTRA);
    uint32_t pose=behavior_i16(link+PC_COMPONENT_FRAME);
    MEM32(sp-60)=link+PC_ACTOR_BOUND_CENTER;
    g_eax=link+PC_ACTOR_BASIS;
    g_edx=behavior_word(link+PC_ACTOR_MODEL);
    player_shift(pose<<PC_BOX_POSE_SHIFT,(pose>>(32-PC_BOX_POSE_SHIFT))&1);
    g_edx=behavior_word(g_edx+PC_MODEL_CONTACT_BOXES);
    g_ecx=pc_contact_boxes(g_edx,pose);
    MEM32(sp-64)=g_ecx;
    MEM32(sp-68)=g_eax;
    behavior_call(0x41c18a,FC_ENTRY(fc_guest_model_point),sp-72,3);
}

static void component_links(uint32_t sp) {
    uint32_t owner=g_esi,descriptor=g_edi;
    uint32_t second=behavior_byte(descriptor+33);
    uint32_t refs=behavior_word(g_ebp+4);
    MEM8(sp+8)=second;
    uint32_t flags=behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS);
    /* Reuse the owner's descriptor but choose the child's behavior
       explicitly. Looking up the descriptor class would create a new
       owner instead of a linked model. See fc_guest_linkinit. */
    MEM32(sp-36)=pc_actor_callback(FC_ACTOR_LINKED_MODEL);
    MEM32(sp-32)=sp-20;
    MEM32(sp-24)=g_ebx=0;
    MEM32(sp-28)=descriptor;
    uint32_t first=MEM32(sp-40);
    if (flags&64) player_test(0);
    else player_flags(FK_TEST,first,255,0);
    behavior_store8(descriptor+32,flags&64?0:first);
    behavior_store8(descriptor+33,0);
    for (unsigned i=0;i<4;i++) MEM32(sp-16+4*i)=behavior_word(refs+20+4*i);
    g_edx=MEM32(sp-8);
    g_eax=MEM32(sp-4);
    MEM32(sp-60)=g_ecx=sp-36;
    behavior_call(0x41c08e,FC_ENTRY(fc_guest_createactor),sp-64,1);
    behavior_store(owner+PC_COMPONENT_LINK,g_eax);
    behavior_store(g_eax+PC_LINKED_PARENT,owner);
    uint32_t link=behavior_word(owner+PC_COMPONENT_LINK);
    behavior_store(link+PC_ACTOR_FLAGS,behavior_word(link+PC_ACTOR_FLAGS)|0x200000);
    link=behavior_word(owner+PC_COMPONENT_LINK);
    g_ecx=0x800000;
    behavior_store(link+PC_ACTOR_FLAGS,behavior_word(link+PC_ACTOR_FLAGS)|g_ecx);
    g_edx=behavior_word(owner+PC_ACTOR_FLAGS)|g_ecx;
    behavior_store(owner+PC_ACTOR_FLAGS,g_edx);
    uint32_t which=behavior_byte(descriptor+PC_COMPONENT_DEF_CLASS);
    player_flags(FK_NARROW(FK_CMP,24),which<<24,33u<<24,which<33);
    if (which==33) component_extra(sp);
    else behavior_store(owner+PC_COMPONENT_EXTRA,0);
    g_eax=behavior_al(g_eax,behavior_byte(descriptor+PC_COMPONENT_DEF_CLASS));
    g_edx=behavior_al(g_edx,MEM8(sp+8));
    behavior_store8(descriptor+33,g_edx);
    if ((g_eax&255)==FC_CLASS_CAPTURE) {
        /* Two three-byte copies fill the pairs of team IDs, actor bytes
           and route steps consumed by fc_guest_capturepoint. */
        for (unsigned i=0;i<2;i++) {
            g_eax=behavior_al(g_eax,behavior_byte(descriptor+72+3*i));
            behavior_store8(owner+PC_CAPTURE_TEAMS+3*i,g_eax);
            g_ecx=behavior_al(g_ecx,behavior_byte(descriptor+73+3*i));
            behavior_store8(owner+PC_CAPTURE_TEAMS+3*i+1,g_ecx);
            g_edx=behavior_al(g_edx,behavior_byte(descriptor+74+3*i));
            behavior_store8(owner+PC_CAPTURE_TEAMS+3*i+2,g_edx);
        }
        behavior_store16(owner+PC_CAPTURE_TRIGGER,behavior_half(descriptor+78));
        g_eax=behavior_word(owner+PC_ACTOR_FLAGS)|1;
        behavior_store8(owner+PC_CAPTURE_SIDE,0);
        behavior_store(owner+PC_ACTOR_FLAGS,g_eax);
    }
    g_ebx=0;
    player_test(0);
}

static void component_models(void) {
    behavior_store(g_esi+PC_COMPONENT_LINK,0);
    behavior_store(g_esi+PC_COMPONENT_EXTRA,0);
    g_ebx=0;
    uint32_t type=behavior_byte(g_edi+PC_COMPONENT_DEF_CLASS);
    player_flags(FK_NARROW(FK_CMP,24),type<<24,FC_COMPONENT_MODEL_CLASS<<24,
                 type<FC_COMPONENT_MODEL_CLASS);
    if (type!=FC_COMPONENT_MODEL_CLASS) return;
    uint32_t data=behavior_word(g_ebp+4);
    for (unsigned i=0;i<FC_COMPONENT_MODEL_COUNT;i++) {
        uint32_t object=behavior_word(data+(i?16+8*i:8));
        g_eax=object?behavior_word(object):0;
        behavior_store(pc_component_model(g_esi,i),g_eax);
    }
    g_ecx=g_esi+PC_COMPONENT_BYTES;
}

static void component_tracking(uint32_t actor,uint32_t descriptor) {
    int16_t raw=(int16_t)behavior_half(descriptor+PC_COMPONENT_DEF_RATE);
    g_ecx=16u*raw;
    g_edx=fc_component_rate(raw,FC_COMPONENT_TRACK_DIVISOR);
    behavior_store16(actor+PC_COMPONENT_RATE,g_edx);
    g_edx=behavior_al(g_edx,behavior_byte(actor+PC_COMPONENT_FLAGS)|FC_POSE_TRACKING);
    g_ecx=behavior_lo(g_ecx,behavior_half(descriptor+PC_COMPONENT_DEF_RANGE));
    behavior_store16(actor+PC_COMPONENT_RANGE,g_ecx);
    behavior_store8(actor+PC_COMPONENT_FLAGS,g_edx);
    behavior_store16(actor+PC_COMPONENT_COUNTDOWN,0);
    behavior_store(actor+PC_COMPONENT_SCAN_TARGET,0);
    g_edx=behavior_al(g_edx,behavior_byte(descriptor+PC_COMPONENT_DEF_FIELD));
    behavior_store8(actor+PC_COMPONENT_FIELD,g_edx);
    g_eax=behavior_half(descriptor+PC_COMPONENT_DEF_VALUE);
    behavior_store16(actor+PC_COMPONENT_VALUE,g_eax);

    /* Write through to the descriptor. Setup rereads it before trying spin. */
    g_eax=behavior_al(g_eax,behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS));
    if (g_eax&FC_COMPONENT_SPIN) {
        g_eax&=~(uint32_t)FC_COMPONENT_SPIN;
        behavior_store8(descriptor+PC_COMPONENT_DEF_FLAGS,g_eax);
    }
}

static void component_spin(uint32_t actor,uint32_t descriptor) {
    int16_t raw=(int16_t)behavior_half(descriptor+PC_COMPONENT_DEF_RATE);
    g_ecx=raw<0;
    g_edx=fc_component_rate(raw,FC_COMPONENT_SPIN_DIVISOR);
    uint32_t mode=behavior_byte(actor+PC_COMPONENT_FLAGS)|FC_POSE_SPINNING;
    behavior_store16(actor+PC_COMPONENT_RATE,g_edx);
    g_edx=behavior_lo(g_edx,behavior_half(descriptor+PC_COMPONENT_DEF_YAW));
    behavior_store16(actor+PC_COMPONENT_SPIN_ANGLE,g_edx);
    behavior_store8(actor+PC_COMPONENT_FLAGS,mode);
}

static void component_setup(uint32_t sp) {
    uint32_t actor=g_esi,descriptor=g_edi;
    g_ecx=behavior_al(g_ecx,MEM8(sp-40));
    behavior_store8(descriptor+32,g_ecx);
    behavior_store8(actor+PC_COMPONENT_FLAGS,0);
    if (behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS)&FC_COMPONENT_AIM_CADENCE)
        behavior_store8(actor+PC_COMPONENT_FLAGS,FC_POSE_USE_CADENCE);
    uint32_t props=behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS);
    player_flags(FK_NARROW(FK_TEST,24),props<<24,FC_COMPONENT_AIM_PITCH<<24,0);
    if (props&FC_COMPONENT_AIM_PITCH) {
        uint32_t mode=behavior_byte(actor+PC_COMPONENT_FLAGS)|FC_POSE_AIM_PITCH;
        behavior_store8(actor+PC_COMPONENT_FLAGS,mode);
        player_flags(FK_NARROW(FK_TEST,24),mode<<24,mode<<24,0);
    }
    g_edx=behavior_i16(descriptor+PC_COMPONENT_DEF_YAW);
    MEM32(sp-60)=g_ebp=actor+PC_ACTOR_BASIS;
    MEM32(sp-64)=0;
    MEM32(sp-68)=0;
    MEM32(sp-72)=g_edx;
    behavior_call(0x41c22d,FC_ENTRY(fc_guest_worldbasis),sp-76,4);
    g_eax=behavior_lo(g_eax,behavior_half(descriptor+PC_COMPONENT_DEF_YAW));
    behavior_store16(actor+PC_COMPONENT_PITCH,0);
    behavior_store16(actor+PC_COMPONENT_HOME,g_eax);
    behavior_store16(actor+PC_COMPONENT_YAW,g_eax);
    g_eax=behavior_al(g_eax,behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS));
    if (fc_component_tracks(g_eax)) component_tracking(actor,descriptor);
    if (behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS)&FC_COMPONENT_SPIN)
        component_spin(actor,descriptor);
}

static void component_anchor(uint32_t sp) {
    uint32_t actor=g_esi,descriptor=g_edi;
    g_eax=behavior_word(actor+PC_COMPONENT_LINK);
    if (g_eax) {
        g_ecx=actor+PC_ACTOR_X;
        player_add(g_eax,PC_ACTOR_MODEL);
        g_eax+=PC_ACTOR_MODEL;
        MEM32(sp-60)=g_ecx;
        MEM32(sp-64)=0;
        MEM32(sp-68)=g_eax;
        behavior_call(0x41c314,FC_ENTRY(fc_guest_frame_socket),sp-72,3);
    } else {
        uint32_t layer=behavior_i8(descriptor+PC_COMPONENT_DEF_LAYER);
        if (!layer) player_test(g_eax=~0u);
        else if (layer==1) {
            g_eax=~1u;
            player_sub(1,1);
        } else {
            g_eax=layer-2;
            player_sub(layer,2);
        }
        MEM32(sp-60)=g_eax;
        MEM32(sp-64)=g_edx=actor+PC_ACTOR_X;
        behavior_call(0x41c33f,FC_ENTRY(fc_guest_floorshift),sp-68,2);
        uint32_t offset=behavior_i16(descriptor+PC_COMPONENT_DEF_HEIGHT)<<4;
        player_add(offset,g_eax);
        g_ecx=offset+g_eax;
        behavior_store(actor+PC_ACTOR_Y,g_ecx);
    }
    MEM32(sp-60)=g_edx=actor+PC_COMPONENT_CADENCE;
    MEM32(sp-64)=g_eax=descriptor+PC_COMPONENT_DEF_CADENCE;
    behavior_call(0x41c35e,FC_ENTRY(fc_guest_cadenceinit),sp-68,2);
    g_ecx=behavior_word(actor+PC_ACTOR_MODEL);
    g_eax=behavior_word(g_ecx+PC_COMPONENT_MODEL_ANIM);
    if (g_eax) {
        player_sub(g_eax,0);
        MEM32(sp-60)=0;
        MEM32(sp-64)=1;
        MEM32(sp-68)=g_edx=actor+PC_COMPONENT_ANIMATION;
        MEM32(sp-72)=g_eax;
        behavior_call(0x41c37b,FC_ENTRY(fc_guest_clip_initialize),sp-76,4);
    }
    uint32_t position=behavior_i16(actor+PC_COMPONENT_FRAME);
    g_edx=behavior_word(actor+PC_ACTOR_MODEL);
    MEM32(sp-60)=actor+PC_ACTOR_BOUND_CENTER;
    g_eax=behavior_word(g_edx+PC_MODEL_CONTACT_BOXES);
    player_shift(position<<PC_BOX_POSE_SHIFT,(position>>(32-PC_BOX_POSE_SHIFT))&1);
    g_ecx=pc_contact_boxes(g_eax,position);
    MEM32(sp-64)=g_ecx;
    MEM32(sp-68)=g_ebp;
    behavior_call(0x41c39a,FC_ENTRY(fc_guest_model_point),sp-72,3);
    uint32_t mode=behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS);
    g_eax=behavior_al(g_eax,mode);
    if (mode&FC_COMPONENT_SUPPORT) {
        player_flags(FK_NARROW(FK_TEST,24),mode<<24,FC_COMPONENT_SUPPORT<<24,0);
        g_ebx=FC_POSE_SUPPORT;
        MEM32(sp-60)=0;
        MEM32(sp-64)=actor;
        behavior_call(0x41c3ae,FC_ENTRY(fc_guest_platformregister),sp-68,2);
        g_eax=behavior_al(g_eax,behavior_byte(actor+PC_COMPONENT_FLAGS)|FC_POSE_SUPPORT);
        behavior_store8(actor+PC_COMPONENT_FLAGS,g_eax);
    }
    if (behavior_byte(descriptor+PC_COMPONENT_DEF_FLAGS)&FC_COMPONENT_LIMIT_YAW) {
        uint32_t flags=behavior_byte(actor+PC_COMPONENT_FLAGS);
        behavior_store8(actor+PC_COMPONENT_FLAGS,flags|FC_POSE_LIMIT_YAW);
    }
}

void fc_guest_segmentmake(void) {
    uint32_t sp=g_esp;
    behavior_save(sp-40);
    g_ebp=MEM32(sp+8);
    g_edi=behavior_word(g_ebp+8);
    MEM8(sp-40)=behavior_byte(g_edi+32);
    uint32_t options=behavior_byte(g_edi+PC_COMPONENT_DEF_FLAGS);
    g_eax=behavior_al(g_eax,options);
    player_flags(FK_NARROW(FK_TEST,24),options<<24,128u<<24,0);
    if (options&128) behavior_store8(g_edi+32,0);
    MEM32(sp-60)=g_ecx=MEM32(sp+12);
    MEM32(sp-64)=g_ebp;
    MEM32(sp-68)=g_esi=MEM32(sp+4);
    MEM32(sp-72)=FC_ACTOR_INIT_METHOD;
    behavior_call(0x41bfbd,FC_ENTRY(fc_guest_common_actor_method),sp-76,4);
    uint32_t type=behavior_byte(g_edi+PC_COMPONENT_DEF_CLASS);
    g_eax=behavior_al(g_eax,type);
    if (fc_component_builds_link(type)) component_links(sp);
    else component_models();
    component_setup(sp);
    component_anchor(sp);
    behavior_return(sp-40);
    player_add(sp-40,40);
    g_esp=sp+4;
}

static void component_common(uint32_t sp) {
    MEM32(sp-20)=g_ecx=MEM32(sp+16);
    MEM32(sp-24)=g_edx=MEM32(sp+12);
    MEM32(sp-28)=g_ebp;
    MEM32(sp-32)=g_edi;
    behavior_call(0x41bf45,FC_ENTRY(fc_guest_common_actor_method),sp-36,4);
    behavior_return(sp);
}

static void component_zero(uint32_t sp) {
    player_test(g_eax=0);
    behavior_return(sp);
}

static void component_capture_players(uint32_t sp,int advance) {
    /* The two player pointers precede the AI controller. Skipped
     * slots still advance the team index. */
    for (;;) {
        if (!advance) {
            uint32_t player=behavior_word(g_ecx);
            g_esi=player;
            if (player && (g_eax=behavior_word(player+PC_ACTOR_PLAYER)) &&
                (g_ebx=behavior_byte(player+PC_ACTOR_TEAM))==g_edx) {
                uint32_t id=behavior_i8(g_eax+PC_PLAYER_INDEX);
                uint32_t scores=behavior_word(PC_SESSION);
                uint32_t stat=pc_capture_counter(scores,PC_SESSION_POINTS,(int8_t)id);
                behavior_store(stat,behavior_word(stat)+1);
                player=behavior_word(g_ecx);
                g_esi=scores=behavior_word(PC_SESSION);
                uint32_t control=behavior_word(player+PC_ACTOR_PLAYER);
                id=behavior_i8(control+PC_PLAYER_INDEX);
                stat=pc_capture_counter(scores,PC_CAPTURE_TOTALS,(int8_t)id);
                g_ebx=behavior_word(stat)+1;
                behavior_store(stat,g_ebx);
                uint32_t rival=behavior_word(PC_CAPTAIN_ACTOR);
                if (rival) {
                    uint32_t ai=behavior_word(rival+PC_ACTOR_CAPTAIN_STATE);
                    behavior_store16(ai+56,behavior_half(ai+56)+1);
                    g_eax=behavior_word(PC_SESSION);
                    behavior_store(g_eax+PC_SESSION_EVENT,8);
                } else {
                    rival=behavior_word(PC_PLAYER_ACTORS+4*(g_edi^1));
                    g_eax=behavior_word(rival+PC_ACTOR_PLAYER);
                    behavior_store16(g_eax+16,behavior_half(g_eax+16)+1);
                }
            }
        }
        advance=0;
        g_ecx+=4;
        ++g_edi;
        player_sub(g_ecx,PC_PLAYER_ACTORS+2*4);
        if (g_ecx>=PC_PLAYER_ACTORS+2*4) break;
    }
    g_edi=MEM32(sp+4);
    component_common(sp);
}

/* Release credits the opposing team. This is separate from the capture
   itself in fc_guest_capturepoint. The opponent counters immediately
   precede the capture counters in both the player and captain records. */
static void component_capture_score(uint32_t sp) {
    if (behavior_word(PC_PLAYER_COUNT)==1 && (g_eax=behavior_word(PC_CAPTAIN_ACTOR)) &&
        (g_ecx=behavior_byte(g_eax+PC_ACTOR_TEAM))==g_edx) {
        uint32_t totals=behavior_word(PC_SESSION);
        g_esi=behavior_word(totals+PC_SESSION_CPU_POINTS)+1;
        behavior_store(totals+PC_SESSION_CPU_POINTS,g_esi);
        totals=behavior_word(PC_SESSION);
        uint32_t count=pc_capture_counter(totals,PC_CAPTURE_TOTALS,1);
        behavior_store(count,behavior_word(count)+1);
        uint32_t player=behavior_word(PC_PLAYER_ACTORS);
        uint32_t control=behavior_word(player+PC_ACTOR_PLAYER);
        behavior_store16(control+16,behavior_half(control+16)+1);
        g_eax=behavior_word(PC_CAPTAIN_ACTOR);
        g_ecx=behavior_word(g_eax+PC_ACTOR_CAPTAIN_STATE);
        behavior_store16(g_ecx+24,0);
        uint32_t saved=behavior_word(g_ebp+PC_ACTOR_KILLER);
        player_flags(FK_TEST,saved,FC_SOURCE_MASK,0);
        MEM32(sp-20)=g_edx=saved&FC_SOURCE_MASK;
        behavior_call(0x41be53,FC_ENTRY(fc_guest_find_actor_by_id),sp-24,1);
        player_test(g_eax);
        if (g_eax) {
            g_eax=behavior_half(g_eax+PC_ACTOR_NUMBER)&0x3fff;
            g_ecx=behavior_word(PC_CAPTAIN_ACTOR);
            uint32_t id=behavior_half(g_ecx+PC_ACTOR_NUMBER);
            player_flags(FK_NARROW(FK_CMP,16),g_eax<<16,id<<16,g_eax<id);
            if (g_eax==id) {
                g_edx=behavior_word(PC_SESSION);
                behavior_store(g_edx+PC_SESSION_EVENT,7);
            }
        }
        component_common(sp);
    } else {
        g_edi=0;
        g_ecx=PC_PLAYER_ACTORS;
        component_capture_players(sp,0);
    }
}

static void component_detach(uint32_t sp) {
    uint32_t options=behavior_byte(g_ebp+PC_COMPONENT_FLAGS);
    if (options&FC_POSE_SUPPORT) {
        player_flags(FK_NARROW(FK_TEST,24),options<<24,FC_POSE_SUPPORT<<24,0);
        MEM32(sp-20)=g_ebp;
        behavior_call(0x41bd9d,FC_ENTRY(fc_guest_floorunlink),sp-24,1);
    }
    uint32_t type=behavior_byte(g_ebp+PC_ACTOR_CLASS);
    fc_frame_cmp8(type,FC_CLASS_CAPTURE);
    if (type==FC_CLASS_CAPTURE) {
        unsigned side=behavior_byte(g_ebp+PC_CAPTURE_SIDE);
        g_eax=behavior_al(g_eax,side);
        player_flags(FK_NARROW(FK_TEST,24),side<<24,side<<24,0);
        if (side) {
            uint32_t bits=behavior_word(g_ebp+PC_ACTOR_FLAGS);
            player_flags(FK_TEST,bits,0x4000000,0);
            if (!(bits&0x4000000)) {
                g_edx=behavior_byte(g_ebp+PC_CAPTURE_TEAMS+(side==1?1:0));
                component_capture_score(sp);
                return;
            }
        }
    }
    component_common(sp);
}

static void component_mirror(uint32_t sp,int start) {
    if (!start) {
        MEM32(sp-20)=g_edx=MEM32(sp+16);
        MEM32(sp-24)=g_eax=MEM32(sp+12);
        MEM32(sp-28)=g_esi=MEM32(sp+8);
        MEM32(sp-32)=g_edi;
        behavior_call(0x41bd04,FC_ENTRY(fc_guest_common_actor_method),sp-36,4);
        g_eax=behavior_word(g_esi+PC_COMPONENT_LINK);
        g_ecx=FC_ACTOR_HIT;
        g_edx=~g_ecx;
        if (g_eax) {
            uint32_t parent=behavior_word(g_esi+PC_ACTOR_FLAGS);
            g_edi=fc_component_tint(parent,behavior_word(g_eax+PC_ACTOR_FLAGS));
            start=1;
        }
    }
    if (start==1) {
        behavior_store(g_eax+PC_ACTOR_FLAGS,g_edi);
        g_eax=behavior_word(g_esi+PC_COMPONENT_LINK);
        g_edi=behavior_lo(g_edi,behavior_half(g_esi+PC_ACTOR_HEALTH));
        behavior_store16(g_eax+PC_ACTOR_HEALTH,g_edi);
    }
    if (start!=2) {
        g_eax=behavior_word(g_esi+PC_COMPONENT_EXTRA);
        if (!g_eax) { component_zero(sp); return; }
        uint32_t parent=behavior_word(g_esi+PC_ACTOR_FLAGS);
        uint32_t child=behavior_word(g_eax+PC_ACTOR_FLAGS);
        behavior_store(g_eax+PC_ACTOR_FLAGS,fc_component_tint(parent,child));
    }
    g_ecx=behavior_word(g_esi+PC_COMPONENT_EXTRA);
    g_edx=behavior_lo(g_edx,behavior_half(g_esi+PC_ACTOR_HEALTH));
    behavior_store16(g_ecx+PC_ACTOR_HEALTH,g_edx);
    component_zero(sp);
}

/* Classes 8 and 36 share the turret tick and link checks. Only class 36
   attempts capture on contact. Its callback can change the links before
   we decide whether to accept the other actor. */
static void component_query(uint32_t sp) {
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+12);
    if (behavior_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_CAPTURE) {
        fc_frame_cmp8(FC_CLASS_CAPTURE,FC_CLASS_CAPTURE);
        MEM32(sp-20)=g_edi;
        MEM32(sp-24)=g_esi;
        behavior_call(0x41bcce,FC_ENTRY(fc_guest_capturepoint),sp-28,2);
    }
    if (behavior_word(g_esi+PC_COMPONENT_LINK)==g_edi) { component_zero(sp); return; }
    uint32_t second=behavior_word(g_esi+PC_COMPONENT_EXTRA);
    if (second==g_edi) { component_zero(sp); return; }
    player_sub(second,g_edi);
    g_eax=1;
    behavior_return(sp);
}

static void component_notify(uint32_t sp,unsigned op) {
    switch (op) {
    case FC_ACTOR_SIZE_METHOD:
        g_eax=PC_COMPONENT_BYTES;
        behavior_return(sp);
        break;
    case FC_ACTOR_INIT_METHOD:
        MEM32(sp-20)=g_eax=MEM32(sp+16);
        MEM32(sp-24)=g_ecx=MEM32(sp+12);
        MEM32(sp-28)=g_edx=MEM32(sp+8);
        behavior_call(0x41bc98,FC_ENTRY(fc_guest_segmentmake),sp-32,3);
        component_zero(sp);
        break;
    case FC_ACTOR_DEATH_METHOD:
        g_eax=behavior_word(g_ebp+PC_COMPONENT_LINK);
        g_ecx=8;
        if (g_eax) behavior_store(g_eax+PC_ACTOR_FLAGS,behavior_word(g_eax+PC_ACTOR_FLAGS)|8);
        g_eax=behavior_word(g_ebp+PC_COMPONENT_EXTRA);
        player_test(g_eax);
        if (g_eax) {
            uint32_t flags=behavior_word(g_eax+PC_ACTOR_FLAGS)|8;
            behavior_store(g_eax+PC_ACTOR_FLAGS,flags);
            player_test(flags);
        }
        component_common(sp);
        break;
    case FC_ACTOR_RELEASE_METHOD: component_detach(sp);break;
    case FC_ACTOR_TICK_METHOD:
        /* fc_guest_poseupdate consumes commands before updating the weapon and aim. */
        MEM32(sp-20)=g_eax=MEM32(sp+12);
        MEM32(sp-24)=g_ecx=MEM32(sp+8);
        behavior_call(0x41bcb1,FC_ENTRY(fc_guest_poseupdate),sp-28,2);
        behavior_return(sp);
        break;
    case FC_HIT_PACKET: case FC_HIT_CONTACT: case FC_HIT_IMPACT:
        component_mirror(sp,0);
        break;
    case FC_ACTOR_QUERY_METHOD: component_query(sp); break;
    default: component_common(sp);break;
    }
}

void fc_guest_aiming_component_method(void) {
    uint32_t sp=g_esp;
    behavior_save(sp);
    g_ebp=MEM32(sp+8);
    g_edi=MEM32(sp+4);
    g_eax=g_edi-1;
    player_sub(g_eax,13);
    if (g_eax<=13) FC_SWITCH(0x41bf54+4*g_eax);
    component_notify(sp,g_edi);
}
void fc_guest_resume_aiming_component_method_0(void) { component_notify(g_esp+16,FC_ACTOR_SIZE_METHOD); }
void fc_guest_resume_aiming_component_method_1(void) { component_notify(g_esp+16,FC_ACTOR_INIT_METHOD); }
void fc_guest_resume_aiming_component_method_2(void) { component_notify(g_esp+16,FC_ACTOR_TICK_METHOD); }
void fc_guest_resume_aiming_component_method_3(void) { component_notify(g_esp+16,FC_ACTOR_QUERY_METHOD); }
void fc_guest_resume_aiming_component_method_4(void) { component_mirror(g_esp+16,0); }
void fc_guest_resume_aiming_component_method_5(void) { component_mirror(g_esp+16,1); }
void fc_guest_resume_aiming_component_method_6(void) { component_mirror(g_esp+16,2); }
void fc_guest_resume_aiming_component_method_7(void) { component_notify(g_esp+16,4); }
void fc_guest_resume_aiming_component_method_8(void) { component_detach(g_esp+16); }
void fc_guest_resume_aiming_component_method_9(void) { component_capture_score(g_esp+16); }
void fc_guest_resume_aiming_component_method_10(void) { component_capture_players(g_esp+16,0); }
void fc_guest_resume_aiming_component_method_11(void) { component_capture_players(g_esp+16,1); }
void fc_guest_resume_aiming_component_method_12(void) { component_common(g_esp+16); }

/* Some states enter here directly from a live animation callback. sp
 * is always the parent's original entry, independent of the resume point. */
static void deployment_finish(uint32_t sp,int terminal) {
    if (!terminal) g_ebx=MEM32(sp-28);
    g_edi=MEM32(sp-24);
    g_esi=MEM32(sp-20);
    g_ebp=MEM32(sp-4);
    player_test(g_eax=0);
    g_esp=sp+4;
}

static void deployment_publish(uint32_t sp) {
    uint32_t actor=g_esi;
    g_edi=actor+40;
    g_ecx=behavior_word(g_edi);
    g_eax=behavior_word(g_ecx+16);
    if (g_eax) {
        player_test(g_eax);
        MEM32(sp-32)=g_edx=behavior_i16(actor+0xd4);
        MEM32(sp-36)=g_edi;
        behavior_call(0x41d9db,FC_ENTRY(fc_guest_frame_bounds),sp-40,2);
    }
    uint32_t index=behavior_i16(actor+0x70);
    uint32_t model=behavior_word(g_edi);
    MEM32(sp-32)=actor+PC_ACTOR_BOUND_CENTER;
    g_eax=behavior_word(model+52);
    g_edx=actor+44;
    player_shift(index<<4,(index>>28)&1);
    MEM32(sp-36)=g_ecx=g_eax+8+16*index;
    MEM32(sp-40)=g_edx;
    behavior_call(0x41d9fc,FC_ENTRY(fc_guest_model_point),sp-44,3);
    if (behavior_byte(actor+0xdd)&64) {
        uint32_t state=behavior_byte(actor+0xdc);
        if (state==1 || state==3) {
            g_edx=behavior_al(g_edx,behavior_byte(actor+0x113));
            behavior_store8(actor+33,g_edx);
        } else if (behavior_byte(actor+0x113)) {
            uint32_t flags=behavior_word(actor+36);
            if (flags&0x400000) {
                player_flags(FK_TEST,flags,0x400000,0);
                g_eax=behavior_i8(actor+34);
                g_ecx=behavior_word(actor+8);
                MEM32(sp-32)=g_eax;
                MEM32(sp-36)=g_ecx;
                behavior_call(0x41da38,FC_ENTRY(fc_guest_channelstop),sp-40,2);
                flags=behavior_word(actor+36);
                behavior_store8(actor+33,0);
                behavior_store(actor+36,flags&~0x400000u);
            }
        }
    }
    deployment_finish(sp,0);
}

static void deployment_play(uint32_t sp) {
    MEM32(sp-40)=g_edx=g_esi+0xc8;
    MEM32(sp-44)=g_esi;
    behavior_call(0x41d985,FC_ENTRY(fc_guest_clip_step),sp-48,4);
    deployment_publish(sp);
}

static void deployment_project(uint32_t sp) {
    uint32_t actor=g_esi;
    MEM32(sp-32)=g_ecx=actor+PC_ACTOR_X;
    MEM32(sp-36)=g_eax;
    MEM32(sp-40)=g_edx=actor+0x100;
    MEM32(sp-44)=g_eax=actor+0xf4;
    behavior_call(0x41d95f,FC_ENTRY(fc_guest_advance),sp-48,4);
    g_ecx=behavior_word(actor+40);
    g_eax=behavior_word(g_ecx+16);
    if (!g_eax) { deployment_publish(sp); return; }
    g_eax=(uint32_t)-((int32_t)g_edi<0);
    g_edi=(g_edi+g_eax)^g_eax;
    player_test(g_edi);
    MEM32(sp-32)=0;
    MEM32(sp-36)=g_edi;
    deployment_play(sp);
}

static void deployment_slide(uint32_t sp,int clamp) {
    if (clamp) {
        g_edi=g_eax;
        behavior_store16(g_esi+0xe2,0);
    }
    uint32_t position=behavior_word(g_esi+0xec)+g_edi;
    behavior_store(g_esi+0xec,position);
    g_ebx=position;
    uint32_t span=behavior_word(g_esi+0xf0);
    FcDeploymentPosition pos=fc_deployment_position(position,span);
    if ((int32_t)span>0) {
        MEM32(sp+4)=position;
        MEM32(sp+8)=pos.scale;
        player_test(pos.fraction);
    } else player_test(span);
    g_eax=pos.fraction;
    deployment_project(sp);
}

static void deployment_move(uint32_t sp) {
    uint32_t actor=g_esi;
    uint32_t rate=behavior_word(actor+0xe8);
    if ((int32_t)rate<=0) {
        player_test(rate);
        MEM32(sp-32)=0;
        MEM32(sp-36)=g_ebx;
        MEM32(sp-40)=g_eax=actor+0xc8;
        MEM32(sp-44)=actor;
        behavior_call(0x41d99a,FC_ENTRY(fc_guest_clip_step),sp-48,4);
        uint32_t state=behavior_byte(actor+0xdc);
        if ((state==1 || state==3) && (g_eax&1)) behavior_store16(actor+0xe2,0);
        deployment_publish(sp);
        return;
    }
    g_ebx*=rate;
    g_edi=g_ebx;
    uint32_t position=behavior_word(actor+0xec);
    int clamp;
    if ((g_ecx&255)==3) {
        g_edi=0u-g_edi;
        clamp=(int32_t)(position+g_edi)<0;
        g_eax=0u-position;
    } else {
        uint32_t span=behavior_word(actor+0xf0);
        clamp=(int32_t)(position+g_edi)>(int32_t)span;
        g_eax=span-position;
    }
    deployment_slide(sp,clamp);
}

static void deployment_rotate(uint32_t sp) {
    uint32_t actor=g_esi;
    uint32_t current=behavior_i16(actor+0xe4);
    uint32_t target=g_eax&4095;
    if (target!=current) {
        FcDeploymentTurn turn=fc_deployment_turn(target,current,g_ebx);
        uint32_t step=turn.step;
        uint32_t yaw=behavior_lo(step,step+behavior_half(actor+0xe4));
        g_edi=actor+44;
        g_edx=turn.magnitude;
        player_flags(FK_TEST,yaw,4095,0);
        g_eax=g_ecx=yaw&4095;
        MEM32(sp-32)=g_edi;
        MEM32(sp-36)=0;
        MEM32(sp-40)=0;
        MEM32(sp-44)=g_eax;
        behavior_store16(actor+0xe4,g_ecx);
        behavior_call(0x41d849,FC_ENTRY(fc_guest_worldbasis),sp-48,4);
        uint32_t index=behavior_i16(actor+0x70);
        g_eax=behavior_word(actor+40);
        MEM32(sp-32)=actor+PC_ACTOR_BOUND_CENTER;
        g_ecx=behavior_word(g_eax+52);
        player_shift(index<<4,(index>>28)&1);
        MEM32(sp-36)=g_edx=g_ecx+16*index+8;
        MEM32(sp-40)=g_edi;
        behavior_call(0x41d868,FC_ENTRY(fc_guest_model_point),sp-44,3);
        behavior_copy(actor+0x78,actor+0x44,3);
    }
    deployment_publish(sp);
}

static void deployment_aim(uint32_t sp) {
    uint32_t actor=g_esi;
    uint32_t flags=behavior_byte(actor+0xdd);
    if (flags&16) {
        g_eax=behavior_lo(g_eax,behavior_half(actor+0xe4))-2048;
    } else if ((flags&4) && behavior_word(actor+0xb8)) {
        g_eax=behavior_word(actor+0xb8);
        g_edi=behavior_word(actor+PC_ACTOR_BOUND_CENTER);
        uint32_t x=behavior_word(g_eax+PC_ACTOR_BOUND_CENTER);
        uint32_t z=behavior_word(g_eax+PC_ACTOR_BOUND_CENTER+8);
        MEM32(sp-32)=x-g_edi;
        g_ecx=behavior_word(actor+PC_ACTOR_BOUND_CENTER+8);
        player_sub(z,g_ecx);
        MEM32(sp-36)=g_edx=z-g_ecx;
        behavior_call(0x41d7da,FC_ENTRY(fc_guest_heading),sp-40,2);
        g_eax>>=12;
    } else {
        deployment_publish(sp);
        return;
    }
    deployment_rotate(sp);
}

static void deployment_scale(void) {
    unsigned rate=behavior_byte(g_esi+0xe6);
    g_ecx=behavior_al(g_ecx,rate);
    g_eax=fc_deployment_interval(g_ebx,rate);
    if (!rate) {
        player_flags(FK_NARROW(FK_TEST,24),0,0,0);
        return;
    }
    g_ecx=rate;
    uint32_t product=g_ebx*rate;
    g_edx=(int32_t)product<0?15:0;
    player_shift(g_eax,((product+g_edx)>>3)&1);
}

static void deployment_exposed(uint32_t sp) {
    uint32_t actor=g_esi;
    g_edx=behavior_word(actor+40);
    g_eax=behavior_word(g_edx+16);
    if (!g_eax) {
        player_test(0);
        MEM32(sp-32)=1;
        MEM32(sp-36)=0;
        MEM32(sp-40)=actor;
        MEM32(sp-44)=g_ebx;
        MEM32(sp-48)=g_edx=actor+0xa0;
        behavior_call(0x41d785,FC_ENTRY(fc_guest_cadenceupdate),sp-52,5);
    } else {
        deployment_scale();
        g_edi=actor+0xc8;
        MEM32(sp-32)=0;
        MEM32(sp-36)=g_eax;
        MEM32(sp-40)=g_edi;
        MEM32(sp-44)=actor;
        behavior_call(0x41d6ff,FC_ENTRY(fc_guest_clip_step),sp-48,4);
        g_edx=behavior_word(actor+0xa0);
        g_ecx=actor+0xa0;
        unsigned request=(g_eax>>1)&63;
        if (g_edx && request==2) {
            g_eax=0;
            player_flags(FK_DEC,1,1,0);
            MEM32(sp-32)=1;
            MEM32(sp-36)=actor;
            MEM32(sp-40)=actor;
            MEM32(sp-44)=g_ecx;
            behavior_call(0x41d729,FC_ENTRY(fc_guest_actordispatch),sp-48,4);
        } else if (g_edx && request==1 && (int16_t)behavior_half(actor+0xe2)>0) {
            g_eax=behavior_byte(actor+0xd9);
            g_edx=behavior_al(g_edx,behavior_byte(actor+0x110));
            if (g_eax!=(g_edx&255)) {
                player_flags(FK_NARROW(FK_CMP,24),g_eax<<24,g_edx<<24,g_eax<(g_edx&255));
                MEM32(sp-32)=0;
                MEM32(sp-36)=0;
                MEM32(sp-40)=actor;
                MEM32(sp-44)=g_ebx;
                MEM32(sp-48)=g_ecx;
                behavior_call(0x41d754,FC_ENTRY(fc_guest_cadenceupdate),sp-52,5);
                if (g_eax&255) {
                    player_test(0);
                    g_ecx=behavior_byte(actor+0x110);
                    MEM32(sp-32)=1;
                    MEM32(sp-36)=1;
                    MEM32(sp-40)=g_ecx;
                    MEM32(sp-44)=g_edi;
                    behavior_call(0x41d76e,FC_ENTRY(fc_guest_clip_select),sp-48,4);
                }
            }
        }
    }
    deployment_aim(sp);
}

static void deployment_hidden(uint32_t sp) {
    g_ecx=behavior_word(g_esi+40);
    if (!behavior_word(g_ecx+16)) { deployment_publish(sp); return; }
    deployment_scale();
    MEM32(sp-32)=0;
    MEM32(sp-36)=g_eax;
    deployment_play(sp);
}

static void deployment_service(uint32_t sp) {
    uint32_t state=behavior_byte(g_esi+0xdc);
    g_ecx=behavior_al(g_ecx,state);
    g_eax=state;
    if (state<=3) FC_SWITCH(0x41da7c+4*state);
    switch (state) {
    case 0:deployment_hidden(sp);break;
    case 1:case 3:deployment_move(sp);break;
    case 2:deployment_exposed(sp);break;
    default:deployment_publish(sp);break;
    }
}

static void deployment_restore(uint32_t sp) {
    uint32_t mask=MEM16(sp+8);
    g_ecx=MEM32(sp-16);
    behavior_store16(g_esi+0xa4,behavior_half(g_esi+0xa4)|mask);
    g_edx=MEM32(sp-12);
    g_eax=MEM32(sp-8);
    behavior_store(g_edi,g_ecx);
    behavior_store(g_edi+4,g_edx);
    behavior_store(g_edi+8,g_eax);
    deployment_service(sp);
}

static void deployment_detect(uint32_t sp) {
    uint32_t actor=g_esi;
    g_edi=actor+PC_ACTOR_X;
    MEM32(sp-32)=0;
    MEM32(sp-36)=0;
    MEM32(sp-40)=actor;
    MEM32(sp-44)=g_ebx;
    MEM32(sp-16)=behavior_word(g_edi);
    uint32_t offset=behavior_word(actor+0x100);
    MEM32(sp-12)=behavior_word(g_edi+4);
    uint32_t x=behavior_word(g_edi)+offset;
    uint32_t z=behavior_word(actor+PC_ACTOR_Z);
    MEM32(sp-8)=behavior_word(g_edi+8);
    uint32_t y=behavior_word(actor+PC_ACTOR_Y);
    behavior_store(g_edi,x);
    y+=behavior_word(actor+0x104);
    uint32_t mask=behavior_half(actor+0xa4);
    behavior_store(g_edi+4,y);
    g_ecx=behavior_word(actor+0x108);
    z+=g_ecx;
    behavior_store(g_edi+8,z);
    behavior_store16(actor+0xa4,mask&0xfff8);
    player_flags(FK_TEST,behavior_al(z,mask),7,0);
    MEM32(sp-48)=g_eax=actor+0xa0;
    MEM32(sp+8)=g_edx=mask&7;
    behavior_call(0x41d62c,FC_ENTRY(fc_guest_cadenceupdate),sp-52,5);
    if (!(g_eax&255)) behavior_store16(actor+0xe2,0);
    else {
        uint32_t bits=behavior_byte(actor+0xdd);
        player_flags(FK_NARROW(FK_TEST,24),bits<<24,128u<<24,0);
        if (bits&128) {
            g_ecx=behavior_word(actor+0xcc);
            uint32_t frame=behavior_half(actor+0xd4);
            g_edx=behavior_lo(g_edx,frame);
            uint32_t expected=behavior_half(g_ecx+6);
            /* The frame mismatch deliberately takes the shifted pose
             * into service. Both PC images skip restoration here. */
            if (frame!=expected) { deployment_service(sp); return; }
            player_flags(FK_NARROW(FK_CMP,16),frame<<16,expected<<16,0);
        }
        MEM32(sp-32)=1;
        MEM32(sp-36)=actor;
        behavior_call(0x41d657,FC_ENTRY(fc_guest_deploychange),sp-40,2);
    }
    deployment_restore(sp);
}

static void deployment_change(uint32_t sp,int target) {
    if (target>=0) MEM32(sp-32)=target;
    MEM32(sp-36)=g_esi;
    behavior_call(0x41d6a3,FC_ENTRY(fc_guest_deploychange),sp-40,2);
    deployment_service(sp);
}

static void deployment_hold(uint32_t sp) {
    uint32_t clip=behavior_byte(g_esi+0xd9);
    g_ecx=behavior_al(g_ecx,clip);
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+0x110));
    if (clip==(g_eax&255)) deployment_service(sp);
    else {
        player_flags(FK_NARROW(FK_CMP,24),clip<<24,g_eax<<24,clip<(g_eax&255));
        deployment_change(sp,3);
    }
}

void fc_guest_deploymotion(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-20)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-24)=g_edi;
    uint32_t actor=g_esi;
    if (behavior_byte(actor+0xdc)==4) {
        player_flags(FK_NARROW(FK_CMP,24),4u<<24,4u<<24,0);
        MEM32(sp-28)=0;
        MEM32(sp-32)=g_eax=MEM32(sp+8);
        MEM32(sp-36)=g_ecx=actor+0xc8;
        MEM32(sp-40)=actor;
        behavior_call(0x41d532,FC_ENTRY(fc_guest_clip_step),sp-44,0);
        g_edx=behavior_i16(actor+0xd4);
        player_add(sp-40,16);
        g_edi=g_eax;
        MEM32(sp-28)=g_edx;
        MEM32(sp-32)=g_eax=actor+40;
        behavior_call(0x41d548,FC_ENTRY(fc_guest_frame_bounds),sp-36,2);
        if ((g_edi&~1u)==6) {
            behavior_store16(actor+28,65535);
            behavior_store8(actor+0xdc,5);
        }
        deployment_finish(sp,1);
        return;
    }
    MEM32(sp-28)=g_ebx;
    g_eax=behavior_al(g_eax,behavior_byte(actor+12));
    if (g_eax&255) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
        MEM32(sp-32)=actor;
        behavior_call(0x41d576,FC_ENTRY(fc_guest_deployqueue),sp-36,1);
    }
    uint32_t bits=behavior_byte(actor+0xdd);
    g_ebx=MEM32(sp+8);
    if ((bits&1) && (int16_t)behavior_half(actor+0xe2)>0) { deployment_service(sp); return; }
    behavior_store16(actor+0xe2,behavior_half(actor+0xe2)-g_ebx);
    if ((int16_t)behavior_half(actor+0xe2)>0) { deployment_service(sp); return; }
    g_eax=behavior_byte(actor+0xdc);
    player_sub(g_eax,3);
    if (g_eax<=3) FC_SWITCH(0x41da6c+4*g_eax);
    switch (g_eax) {
    case 0:deployment_detect(sp);break;
    case 1:deployment_change(sp,2);break;
    case 2:deployment_hold(sp);break;
    case 3:deployment_change(sp,0);break;
    default:deployment_service(sp);break;
    }
}
void fc_guest_resume_deploymotion_0(void) { deployment_detect(g_ebp+4); }
void fc_guest_resume_deploymotion_1(void) { deployment_restore(g_ebp+4); }
void fc_guest_resume_deploymotion_2(void) { deployment_change(g_ebp+4,2); }
void fc_guest_resume_deploymotion_3(void) { deployment_hold(g_ebp+4); }
void fc_guest_resume_deploymotion_4(void) { deployment_change(g_ebp+4,0); }
void fc_guest_resume_deploymotion_5(void) { deployment_change(g_ebp+4,-1); }
void fc_guest_resume_deploymotion_6(void) { deployment_service(g_ebp+4); }
void fc_guest_resume_deploymotion_7(void) { deployment_exposed(g_ebp+4); }
void fc_guest_resume_deploymotion_8(void) { deployment_aim(g_ebp+4); }
void fc_guest_resume_deploymotion_9(void) { deployment_rotate(g_ebp+4); }
void fc_guest_resume_deploymotion_10(void) { deployment_hidden(g_ebp+4); }
void fc_guest_resume_deploymotion_11(void) { deployment_move(g_ebp+4); }
void fc_guest_resume_deploymotion_12(void) { deployment_slide(g_ebp+4,1); }
void fc_guest_resume_deploymotion_13(void) { deployment_project(g_ebp+4); }
void fc_guest_resume_deploymotion_14(void) { deployment_play(g_ebp+4); }
void fc_guest_resume_deploymotion_15(void) { deployment_publish(g_ebp+4); }

/* The target check reuses the low byte of elapsed time after movement.
 * Its full original value stays available to the steering calls. */
static void patrol_finish(uint32_t sp) {
    behavior_return(sp-12);
    player_add(sp-12,12);
    g_esp=sp+4;
}

static void patrol_pair(uint32_t sp,uint32_t site,void (*call)(void),uint32_t arg) {
    MEM32(sp-32)=arg;
    MEM32(sp-36)=g_esi;
    behavior_call(site,call,sp-40,2);
}

static void patrol_args(uint32_t sp,uint32_t site,void (*call)(void),uint32_t arg,uint32_t value) {
    MEM32(sp-32)=value;
    MEM32(sp-36)=arg;
    MEM32(sp-40)=g_esi;
    behavior_call(site,call,sp-44,3);
}

static void patrol_request(uint32_t sp) {
    player_flags(FK_TEST,g_eax,255,0);
    g_eax&=255;
    patrol_pair(sp,0x41b3ba,FC_ENTRY(fc_guest_modelrequest),g_eax);
    patrol_finish(sp);
}

static void patrol_animation(uint32_t sp) {
    uint32_t actor=g_esi;
    if (behavior_byte(actor+0x118)&64) {
        g_ecx=behavior_al(g_ecx,behavior_byte(actor+PC_PATROL_REQUESTED_CLIP));
        g_eax=behavior_al(g_eax,behavior_byte(actor+PC_PATROL_TURN_CLIP));
        if ((g_ecx&255)!=(g_eax&255)) {
            g_eax=behavior_al(g_eax,MEM8(sp+8));
            if (g_eax&255) {
                g_eax=behavior_al(g_eax,behavior_byte(actor+PC_PATROL_ATTACK_CLIP));
                if ((g_ecx&255)!=(g_eax&255)) { patrol_request(sp); return; }
            } else if (g_ecx&255) {
                player_flags(FK_NARROW(FK_TEST,24),g_ecx<<24,g_ecx<<24,0);
                patrol_pair(sp,0x41b361,FC_ENTRY(fc_guest_modelrequest),0);
            }
        }
        patrol_finish(sp);
        return;
    }
    int fast=behavior_byte(actor+PC_PATROL_FLAGS)&1;
    if (!fast) {
        int32_t value=(int16_t)behavior_half(actor+0x158);
        g_ecx=behavior_word(actor+PC_PATROL_SPEED);
        g_eax=(uint32_t)((value>=0?value/4:-((3-value)/4))+2);
        fast=(int32_t)g_ecx>(int32_t)g_eax;
    }
    g_eax=behavior_al(g_eax,behavior_byte(actor+(fast?PC_PATROL_FAST_CLIP:PC_PATROL_SLOW_CLIP)));
    g_ecx=behavior_al(g_ecx,behavior_byte(actor+PC_PATROL_REQUESTED_CLIP));
    if ((g_eax&255)!=(g_ecx&255)) patrol_request(sp);
    else patrol_finish(sp);
}

static void patrol_commit(uint32_t sp,int clear) {
    if (clear) {
        MEM32(sp-32)=0;
        MEM32(sp-36)=0;
    }
    MEM32(sp-40)=g_esi;
    behavior_call(0x41b325,FC_ENTRY(fc_guest_patrolpolicy),sp-44,3);
    patrol_animation(sp);
}

static void patrol_post(uint32_t sp,uint32_t state) {
    uint32_t actor=g_esi;
    switch (state) {
    case 0:
        g_eax=behavior_al(g_eax,MEM8(sp+8));
        if (g_eax&255) {
            player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
            patrol_args(sp,0x41b228,FC_ENTRY(fc_guest_patrolpolicy),1,g_ebp);
        }
        if (!behavior_half(actor+0x10e)) {
            g_eax=behavior_lo(g_eax,behavior_half(actor+0x10c));
            behavior_store16(actor+0x10e,g_eax);
        }
        break;
    case 1:
        g_eax=behavior_al(g_eax,MEM8(sp+8));
        if (!(g_eax&255)) {
            player_flags(FK_NARROW(FK_TEST,24),0,0,0);
            patrol_commit(sp,1);
            return;
        }
        break;
    case 2:
        g_eax=behavior_word(actor+0x138);
        if (!g_eax) {
            player_test(0);
            patrol_commit(sp,1);
            return;
        }
        g_ecx=behavior_i16(actor+0x158);
        {
            uint32_t speed=behavior_word(actor+PC_PATROL_SPEED);
            if ((int32_t)speed<(int32_t)g_ecx) {
                player_sub(speed,g_ecx);
                MEM32(sp-32)=actor;
                behavior_call(0x41b284,FC_ENTRY(fc_guest_resetpair),sp-36,1);
            }
        }
        break;
    case 3:
        g_eax=behavior_word(actor+0x118);
        if (g_eax&0xf000000) behavior_store(actor+0x118,g_eax&=0xf0ffffff);
        break;
    case 5:
        g_eax=behavior_al(g_eax,MEM8(sp+8));
        if (g_eax&255) {
            player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
            MEM32(sp-32)=g_ebp;
            MEM32(sp-36)=1;
            patrol_commit(sp,0);
            return;
        }
        g_eax=behavior_word(actor+0x118);
        if (!(g_eax&64)) {
            g_ecx=behavior_word(actor+PC_PATROL_SPEED);
            if (!g_ecx) behavior_store(actor+0x118,g_eax|=64);
            if (behavior_half(actor+0x10e)) behavior_store16(actor+0x10e,0);
        }
        break;
    case 6:
        g_edx=behavior_lo(g_edx,behavior_half(actor+0x124));
        if ((g_edx&65535)==behavior_half(actor+0x11e)) {
            uint32_t remaining=behavior_half(actor+0xc0);
            player_flags(FK_NARROW(FK_CMP,16),remaining<<16,0,0);
            if ((int16_t)remaining>=0) {
                g_eax=behavior_word(actor+PC_PATROL_CADENCE);
                g_ecx=behavior_lo(g_ecx,behavior_half(g_eax+4));
                behavior_store16(actor+0xc0,g_ecx);
            }
            g_edx=behavior_lo(g_edx,behavior_half(actor+30));
            behavior_store16(actor+28,g_edx);
            patrol_commit(sp,1);
            return;
        }
        break;
    }
    patrol_animation(sp);
}

static void patrol_retreat(uint32_t sp) {
    uint32_t actor=g_esi;
    if (!(behavior_byte(actor+PC_PATROL_FLAGS)&2) && (int16_t)behavior_half(actor+PC_ACTOR_HEALTH)<5) {
        unsigned mode=behavior_byte(actor+PC_PATROL_MODE);
        g_eax=behavior_al(g_eax,mode);
        if (mode!=7 && mode!=4 && mode!=6) {
            player_flags(FK_NARROW(FK_CMP,24),mode<<24,6u<<24,mode<6);
            patrol_args(sp,0x41b1bc,FC_ENTRY(fc_guest_patrolpolicy),6,0);
            if (!(g_eax&255)) {
                g_ecx=behavior_word(actor+0x118);
                g_eax=(g_ecx>>24)&15;
                if (g_eax>=1 && g_eax<=6) {
                    g_eax=(g_eax+8)<<24;
                    g_ecx=(g_ecx&0xf0ffffff)|g_eax;
                    player_test(g_ecx);
                    behavior_store(actor+0x118,g_ecx);
                } else player_sub(g_eax,g_eax?6:1);
                MEM32(sp-32)=actor;
                behavior_store8(actor+PC_PATROL_MODE,2);
                behavior_call(0x41b1fc,FC_ENTRY(fc_guest_resetpair),sp-36,1);
            }
        }
    }
    g_eax=behavior_byte(actor+PC_PATROL_MODE);
    if (g_eax<=6) FC_SWITCH(0x41b3e0+4*g_eax);
    patrol_post(sp,g_eax);
}

static void patrol_stopped(uint32_t sp) {
    uint32_t actor=g_esi;
    if ((int16_t)behavior_half(actor+0x122)<-1) {
        uint32_t mode=behavior_byte(actor+PC_PATROL_MODE);
        if (mode!=5) {
            player_flags(FK_NARROW(FK_CMP,24),mode<<24,5u<<24,mode<5);
            patrol_args(sp,0x41afc2,FC_ENTRY(fc_guest_patrolpolicy),5,g_ebp);
        }
        g_eax=behavior_al(g_eax,MEM8(sp+8));
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
        if (g_eax&255) patrol_args(sp,0x41afd5,FC_ENTRY(fc_guest_patrolhit),g_ebp,g_ebx);
        else patrol_pair(sp,0x41afe5,FC_ENTRY(fc_guest_modelrequest),0);
        return;
    }
    if ((int16_t)behavior_half(actor+0x10e)>0) {
        uint32_t direction=behavior_half(actor+0x12a);
        g_eax=behavior_lo(g_eax,direction);
        uint32_t facing=behavior_half(actor+0x15c);
        if (direction!=facing) {
            player_flags(FK_NARROW(FK_CMP,16),facing<<16,direction<<16,facing<direction);
            g_ecx=(uint32_t)(int16_t)direction;
            patrol_args(sp,0x41b016,FC_ENTRY(fc_guest_turnstep),g_ecx,g_ebx);
            g_ecx=behavior_i16(actor+0x15c);
            g_edi=behavior_lo(g_edi,behavior_half(actor+0x12a));
            g_edx=(uint32_t)(int16_t)g_edi;
            g_eax=(uint32_t)-((int32_t)g_ecx<(int32_t)g_edx);
            g_ebx=(g_eax+g_ecx-g_edx)^g_eax;
            if (g_ebx<=64) behavior_store16(actor+0x15c,g_edi);
        } else {
            player_flags(FK_TEST,g_ecx,~64u,0);
            g_ecx&=~64u;
            MEM32(sp-32)=actor;
            behavior_store(actor+0x118,g_ecx);
            behavior_store(actor+PC_PATROL_SPEED,0);
            behavior_call(0x41b067,FC_ENTRY(fc_guest_vehiclepose),sp-36,1);
            g_edx=behavior_byte(actor+PC_PATROL_SLOW_CLIP);
            patrol_pair(sp,0x41b079,FC_ENTRY(fc_guest_modelrequest),g_edx);
        }
        return;
    }
    uint32_t mode=behavior_byte(actor+PC_PATROL_MODE);
    g_ecx=behavior_al(g_ecx,mode);
    if (mode==5) return;
    g_eax=behavior_al(g_eax,MEM8(sp+8));
    if (g_eax&255) {
        g_eax=behavior_i16(actor+0xaa)<<4;
        if ((int32_t)g_edi<=(int32_t)g_eax) {
            uint32_t request=behavior_byte(actor+PC_PATROL_ACTION);
            if (request!=2) {
                player_flags(FK_NARROW(FK_CMP,24),request<<24,2u<<24,request<2);
                patrol_args(sp,0x41b0bb,FC_ENTRY(fc_guest_patrolhit),g_ebp,g_ebx);
            }
            return;
        }
    }
    player_flags(FK_NARROW(FK_CMP,24),mode<<24,1u<<24,mode<1);
    if (mode==1) patrol_args(sp,0x41b0d1,FC_ENTRY(fc_guest_patrolpolicy),0,g_ebp);
    MEM32(sp-32)=actor;
    behavior_call(0x41b0da,FC_ENTRY(fc_guest_holdpair),sp-36,1);
}

static void patrol_running(uint32_t sp) {
    uint32_t actor=g_esi;
    unsigned mode=behavior_byte(actor+PC_PATROL_MODE);
    g_edx=behavior_al(g_edx,mode);
    g_ecx=behavior_al(g_ecx,0);
    if (fc_patrol_can_engage(mode)) {
        g_eax=behavior_al(g_eax,MEM8(sp+8));
        if (g_eax&255) {
            g_eax=behavior_i16(actor+0x15a)<<4;
            if ((int32_t)g_edi<=(int32_t)g_eax && !(behavior_byte(actor+PC_PATROL_FLAGS)&128)) {
                g_eax=behavior_word(actor+PC_PATROL_SPEED);
                if (g_eax) behavior_store16(actor+0x10e,0);
                else {
                    if (!mode) {
                        player_flags(FK_NARROW(FK_TEST,24),0,0,0);
                        patrol_args(sp,0x41b12e,FC_ENTRY(fc_guest_patrolpolicy),1,g_ebp);
                    }
                    g_eax=behavior_word(actor+0x118)|64;
                    g_ecx=behavior_lo(g_ecx,behavior_half(actor+0x12a));
                    behavior_store(actor+0x118,g_eax);
                    player_test(g_eax=0);
                    behavior_store(actor+PC_PATROL_SPEED,0);
                    behavior_store16(actor+0x10e,0);
                    behavior_store16(actor+0x15c,g_ecx);
                    patrol_args(sp,0x41b164,FC_ENTRY(fc_guest_patrolhit),g_ebp,g_ebx);
                }
                g_ecx=behavior_al(g_ecx,1);
                return;
            }
        }
    }
    if (!behavior_half(actor+0x10e)) {
        g_edx=behavior_lo(g_edx,behavior_half(actor+0x10c));
        behavior_store16(actor+0x10e,g_edx);
    }
}

static void patrol_move(uint32_t sp) {
    uint32_t actor=g_esi;
    MEM32(sp-32)=g_ebx;
    MEM32(sp-36)=actor;
    MEM32(sp-40)=6;
    behavior_call(0x41af00,FC_ENTRY(fc_guest_routecontact),sp-44,3);
    g_eax=behavior_al(g_eax,behavior_byte(actor+PC_PATROL_MODE));
    if ((g_eax&255)!=6) {
        g_eax=behavior_lo(g_eax,behavior_half(actor+0xc0));
        if (!(g_eax&65535)) {
            player_flags(FK_NARROW(FK_CMP,16),0,1u<<16,1);
            patrol_args(sp,0x41af29,FC_ENTRY(fc_guest_patrolpolicy),6,0);
        }
    }
    g_ebp=behavior_word(actor+0xb8);
    if (g_ebp) {
        g_ecx=behavior_word(g_ebp+PC_ACTOR_ID);
        g_eax=behavior_word(actor+0xbc);
    }
    if (g_ebp && g_ecx==g_eax) {
        MEM8(sp+8)=1;
        uint32_t x=behavior_word(g_ebp+PC_ACTOR_BOUND_CENTER);
        uint32_t self=behavior_word(actor+PC_ACTOR_BOUND_CENTER);
        g_edi=behavior_word(actor+PC_ACTOR_BOUND_CENTER+4);
        MEM32(sp-12)=x-self;
        uint32_t y=behavior_word(g_ebp+PC_ACTOR_BOUND_CENTER+4);
        uint32_t z=behavior_word(actor+PC_ACTOR_BOUND_CENTER+8);
        MEM32(sp-8)=g_eax=y-g_edi;
        uint32_t target=behavior_word(g_ebp+PC_ACTOR_BOUND_CENTER+8);
        player_sub(target,z);
        g_ecx=target-z;
        MEM32(sp-32)=g_edx=sp-12;
        MEM32(sp-4)=g_ecx;
        behavior_call(0x41af82,FC_ENTRY(fc_guest_length),sp-36,1);
        g_edx=behavior_word(actor+0x68);
        g_edi=g_eax;
        g_eax=behavior_word(g_ebp+0x68)+g_edx;
        g_edi-=g_eax;
    } else {
        g_eax=behavior_al(g_eax,0);
        MEM8(sp+8)=0;
        g_edi=MEM32(sp+8);
    }
    g_ecx=behavior_word(actor+0x118);
    if (g_ecx&64) patrol_stopped(sp);
    else patrol_running(sp);
    patrol_retreat(sp);
}

/* Class 26 keeps the requested clip even when the model substitutes
 * a variant. A turn gets 21 ticks per elapsed unit, ahead of the action
 * and mode checks. The unscaled elapsed value stays in EBX for movement. */
static void patrol_advance_clip(uint32_t sp,uint32_t actor) {
    if (behavior_byte(actor+PC_PATROL_ACTION)) {
        uint32_t requested=behavior_byte(actor+PC_PATROL_REQUESTED_CLIP);
        uint32_t attack=behavior_byte(actor+PC_PATROL_ATTACK_CLIP);
        g_ecx=requested==attack?behavior_al(g_ecx,requested):requested;
        if (!fc_patrol_keeps_action(requested,attack)) behavior_store8(actor+PC_PATROL_ACTION,0);
    }
    uint32_t clip=behavior_byte(actor+PC_PATROL_REQUESTED_CLIP);
    uint32_t turn=behavior_byte(actor+PC_PATROL_TURN_CLIP);
    g_ecx=behavior_al(g_ecx,turn);
    g_ebx=MEM32(sp+8);
    if (clip==turn) {
        player_sub(g_ebx*8,g_ebx);
        g_eax=g_ebx*21;
    } else {
        unsigned action=behavior_byte(actor+PC_PATROL_ACTION);
        g_eax=g_ebx;
        player_flags(FK_NARROW(FK_TEST,24),action<<24,action<<24,0);
        if (!action) {
            uint32_t mode=behavior_byte(actor+PC_PATROL_MODE);
            unsigned last=mode==7?7:8;
            player_flags(FK_NARROW(FK_CMP,24),mode<<24,last<<24,mode<last);
            if (fc_patrol_speed_and_cadence(mode)) g_eax=behavior_word(actor+PC_PATROL_SPEED)*g_ebx;
        }
    }
    g_edi=actor+PC_PATROL_ANIMATION;
    MEM32(sp-32)=0;
    MEM32(sp-36)=g_eax;
    MEM32(sp-40)=g_edi;
    MEM32(sp-44)=actor;
    behavior_call(0x41ae2d,FC_ENTRY(fc_guest_clip_step),sp-48,4);
}

static void patrol_dispatch(uint32_t sp,uint32_t actor) {
    g_ecx=actor+PC_PATROL_CADENCE;
    MEM32(sp-32)=1;
    MEM32(sp-36)=actor;
    MEM32(sp-40)=actor;
    MEM32(sp-44)=g_ecx;
    behavior_store8(actor+PC_PATROL_ACTION,1);
    behavior_call(0x41ae5e,FC_ENTRY(fc_guest_actordispatch),sp-48,4);
}

/* Read the live attack clip after the cadence check succeeds. Publish
 * the action before selecting the next clip. */
static void patrol_check_attack(uint32_t sp,uint32_t actor) {
    MEM32(sp-32)=0;
    MEM32(sp-36)=0;
    MEM32(sp-40)=actor;
    MEM32(sp-44)=g_ebx;
    MEM32(sp-48)=g_edx=actor+PC_PATROL_CADENCE;
    behavior_call(0x41ae72,FC_ENTRY(fc_guest_cadenceupdate),sp-52,5);
    if (g_eax&255) {
        unsigned attack=behavior_byte(actor+PC_PATROL_ATTACK_CLIP);
        player_flags(FK_INC,attack,1,0);
        g_eax=attack+1;
        behavior_store8(actor+PC_PATROL_ACTION,2);
        MEM32(sp-32)=1;
        MEM32(sp-36)=1;
        MEM32(sp-40)=g_eax;
        MEM32(sp-44)=g_edi;
        behavior_call(0x41ae94,FC_ENTRY(fc_guest_clip_select),sp-48,4);
    }
}

/* Bit zero reports completion. Compare the entire remaining word on
 * each pass. The end event bypasses bounds, cadence and movement. */
static int patrol_process_clip_events(uint32_t sp,uint32_t actor) {
    uint32_t carry=g_eax&1;
    g_ebp=g_eax>>1;
    player_shift(g_ebp,carry);
    while (g_ebp) {
        enum FcPatrolEvent event=fc_patrol_clip_event(g_ebp);
        if (event==FC_PATROL_NO_EVENT) {
            g_eax=g_ebp-3;
        } else {
            g_eax=0;
            player_flags(FK_DEC,1,1,carry);
            if (event==FC_PATROL_END) {
                patrol_args(sp,0x41b3cf,FC_ENTRY(fc_guest_actorend),1,1);
                return 1;
            }
            if (event==FC_PATROL_DISPATCH) patrol_dispatch(sp,actor);
            else patrol_check_attack(sp,actor);
        }
        carry=(g_ebp>>5)&1;
        g_ebp>>=6;
        player_shift(g_ebp,carry);
    }
    return 0;
}

static void patrol_clock(uint32_t sp) {
    uint32_t actor=g_esi;
    patrol_advance_clip(sp,actor);
    if (patrol_process_clip_events(sp,actor)) { patrol_finish(sp); return; }

    /* Refresh frame bounds before checking the live action and mode. */
    g_ecx=behavior_i16(actor+PC_PATROL_FRAME);
    MEM32(sp-32)=g_ecx;
    MEM32(sp-36)=g_edx=actor+PC_ACTOR_MODEL;
    behavior_call(0x41aead,FC_ENTRY(fc_guest_frame_bounds),sp-40,2);
    g_eax=behavior_al(g_eax,behavior_byte(actor+PC_PATROL_ACTION));
    if (!(g_eax&255)) {
        uint32_t mode=behavior_byte(actor+PC_PATROL_MODE);
        if (fc_patrol_speed_and_cadence(mode)) {
            player_flags(FK_NARROW(FK_CMP,24),mode<<24,8u<<24,mode<8);
            MEM32(sp-32)=1;
            MEM32(sp-36)=0;
            MEM32(sp-40)=actor;
            MEM32(sp-44)=g_ebx;
            MEM32(sp-48)=g_eax=actor+PC_PATROL_CADENCE;
            behavior_call(0x41aeda,FC_ENTRY(fc_guest_cadenceupdate),sp-52,5);
        }
    }
    unsigned mode=behavior_byte(actor+PC_PATROL_MODE);
    g_eax=behavior_al(g_eax,mode);
    if (mode==7) { patrol_finish(sp); return; }
    unsigned last=mode==8?7:8;
    player_flags(FK_NARROW(FK_CMP,24),mode<<24,last<<24,mode<last);
    patrol_move(sp);
}

void fc_guest_patrolmotion(void) {
    uint32_t sp=g_esp;
    behavior_save(sp-12);
    MEM32(sp-32)=g_esi=MEM32(sp+4);
    player_sub(sp,12);
    behavior_call(0x41ad9c,FC_ENTRY(fc_guest_patrolqueue),sp-36,1);
    patrol_clock(sp);
}

void fc_guest_resume_patrolmotion_0(void) { patrol_retreat(g_esp+28); }
void fc_guest_resume_patrolmotion_1(void) { patrol_post(g_esp+28,0); }
void fc_guest_resume_patrolmotion_2(void) { patrol_post(g_esp+28,1); }
void fc_guest_resume_patrolmotion_3(void) { patrol_post(g_esp+28,2); }
void fc_guest_resume_patrolmotion_4(void) { patrol_post(g_esp+28,3); }
void fc_guest_resume_patrolmotion_5(void) { patrol_post(g_esp+28,5); }
void fc_guest_resume_patrolmotion_6(void) { patrol_post(g_esp+28,6); }
void fc_guest_resume_patrolmotion_7(void) { patrol_commit(g_esp+28,1); }
void fc_guest_resume_patrolmotion_8(void) { patrol_commit(g_esp+36,0); }
void fc_guest_resume_patrolmotion_9(void) { patrol_animation(g_esp+28); }
void fc_guest_resume_patrolmotion_10(void) { patrol_request(g_esp+28); }
