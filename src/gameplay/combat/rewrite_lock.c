/* Mapping of actor and target slots to the lock policy. */
#include "gameplay/player/rewrite_player_frame.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "rewrite_lock.h"
#include "native_lock.h"
#include "gameplay/actors/actor_class.h"
#include "math/native_vector.h"

static uint32_t lock_word(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static uint32_t lock_byte(uint32_t p) {
    uint32_t v=MEM8(p);
    return v;
}
static void lock_store(uint32_t p,uint32_t v) {
    MEM32(p)=v;
}
static int visible_distance(uint32_t sp,uint32_t source,uint32_t target,uint32_t maximum) {
    uint32_t tx=lock_word(target+PC_ACTOR_X);
    uint32_t dx=tx-lock_word(source+PC_ACTOR_X);
    MEM32(sp+8)=dx;
    g_edx=target;
    int side=fc_lock_axis(dx,maximum);
    if (side>0) return 0;
    g_ecx=0u-maximum;
    if (side<0) return 0;
    uint32_t tz=lock_word(target+PC_ACTOR_Z);
    uint32_t origin=lock_word(source+PC_ACTOR_Z);
    uint32_t dz=tz-origin;
    MEM32(sp+4)=dz;
    if (fc_lock_axis(dz,maximum)) return 0;
    uint32_t xx=fc_fixed_product(dx,dx),zz=fc_fixed_product(dz,dz);
    g_ebp=sp-4; g_ebx=source; g_esi=origin; g_edi=maximum;
    g_eax=xx+zz; g_ecx=xx; g_edx=zz&0xffff0000u;
    player_add(zz,xx);
    player_call(FC_ENTRY(fc_guest_sqrt_q16),sp-24,1,g_eax,0,0,0);
    uint32_t distance=g_eax;
    if (!fc_lock_less(distance,maximum)) return 0;
    uint32_t cutoff=MEM32(sp+16);
    enum FcFacingTest test=fc_lock_facing(distance,cutoff);
    if (test==FC_LOCK_UNRESTRICTED) {
        player_sub(cutoff,0xffff0000u);
        return 1;
    }
    if (test==FC_LOCK_NEAR) {
        player_sub(distance,8);
        return 1;
    }
    uint32_t facing=source+(lock_byte(source+PC_ACTOR_CLASS)==FC_CLASS_PLAYER?0xa0:0x78);
    uint32_t fx=lock_word(facing);
    uint32_t fz=lock_word(facing+8);
    MEM32(sp+12)=fx;
    MEM32(sp+16)=fz;
    FcLockProjection p=fc_lock_project(distance,dx,dz,fx,fz);
    if (fc_lock_less(0,p.dot)) {
        g_ecx=distance>>1;
        MEM32(sp+4)=p.scale;
        MEM32(sp+8)=p.dot;
    } else {
        g_ecx=0u-p.dot;
        MEM32(sp+4)=g_ecx;
        MEM32(sp+8)=p.scale;
    }
    g_edx=p.magnitude&0xffff0000u;
    player_sub(p.projection,cutoff);
    return !fc_lock_less(p.projection,cutoff);
}
void fc_guest_lock_range(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp; MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi; MEM32(sp-16)=g_edi;
    if (!visible_distance(sp,MEM32(sp+4),MEM32(sp+8),MEM32(sp+12))) {
        g_eax=~0u;
        player_test(g_eax);
    }
    g_ebp=MEM32(sp-4); g_ebx=MEM32(sp-8);
    g_esi=MEM32(sp-12); g_edi=MEM32(sp-16);
    g_esp=sp+4;
}

static uint32_t lock_count(void) { return lock_word(PC_ACTIVE_COUNT); }
static uint32_t lock_item(uint32_t i) { return lock_word(PC_ACTIVE_SLOTS+4*i); }
static uint32_t lock_team(uint32_t a) { return lock_byte(a+PC_ACTOR_TEAM); }
static uint32_t lock_identity(uint32_t a) { return lock_word(a+PC_ACTOR_ID); }
static uint32_t lock_flags(uint32_t a) { return lock_word(a+PC_ACTOR_FLAGS); }
static uint32_t candidate_range(uint32_t source,uint32_t target,uint32_t index,uint32_t best,
                                uint32_t maximum,uint32_t cutoff,uint32_t team,uint32_t flags) {
    g_ebp=index; g_ebx=best; g_esi=target; g_edi=source;
    g_eax=maximum; g_edx=cutoff;
    uint32_t cursor=index?PC_ACTIVE_SLOTS+4*index:g_ecx;
    g_ecx=(cursor&~255u)|team;
    player_flags(FK_TEST,flags,FC_LOCK_INELIGIBLE,0);
    player_call(FC_ENTRY(fc_guest_lock_range),g_esp-20,4,source,target,maximum,cutoff);
    return g_eax;
}
void fc_guest_lock_scan(void) {
    static const FcLockList list={lock_count,lock_item,lock_team,lock_identity,lock_flags,candidate_range};
    uint32_t sp=g_esp;
    MEM32(sp-8)=g_ebx; MEM32(sp-12)=g_ebp;
    uint32_t si=g_esi,di=g_edi;
    g_esp=sp-20;
    FcLockScan scan=fc_scan_locks(&list,MEM32(sp+4),MEM32(sp+8),MEM32(sp+12),MEM32(sp+16));
    if (scan.examined) {
        MEM32(sp-16)=di; MEM32(sp-20)=si;
        MEM32(sp+4)=PC_ACTIVE_SLOTS+4*scan.examined;
        player_sub(scan.examined,scan.count);
    } else player_sub(scan.count,0);
    MEM32(sp-4)=scan.winner;
    g_eax=g_ecx=scan.winner;
    g_esi=si; g_edi=di;
    g_ebx=MEM32(sp-8); g_ebp=MEM32(sp-12);
    g_esp=sp+4;
}

void fc_guest_lock_acquire(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4),automatic=MEM8(sp+8);
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_esi;
    g_ebx=(g_ebx&~255u)|automatic;
    uint32_t state=lock_word(actor+PC_ACTOR_PLAYER);
    g_esi=state; g_eax=actor;
    player_flags(FK_NARROW(FK_TEST,24),automatic<<24,automatic<<24,0);
    g_ecx=lock_word(state+PC_PLAYER_TARGET);
    if (automatic) player_test(g_ecx);
    FcLockCycle cycle=fc_lock_cycle(automatic,g_ecx);
    if (cycle.remember_current) {
        /* The automatic empty-slot test precedes a separate copy. */
        if (automatic) g_ecx=lock_word(state+PC_PLAYER_TARGET);
        lock_store(state+PC_PLAYER_EXCLUDE,g_ecx);
    }
    g_edx=lock_word(state+PC_PLAYER_EXCLUDE);
    player_call(FC_ENTRY(fc_guest_lock_scan),sp-28,4,actor,g_edx,FC_LOCK_RADIUS,FC_LOCK_PICK);
    player_test(g_eax);
    if (g_eax) {
        /* Publish the slot first. Read its occupant after the scan,
           then release the exclusion only after remembering the ID. */
        lock_store(state+PC_PLAYER_TARGET,g_eax);
        g_eax=lock_word(g_eax+PC_ACTOR_ID);
        player_flags(FK_NARROW(FK_TEST,24),automatic<<24,automatic<<24,0);
        lock_store(state+PC_PLAYER_TARGET_ID,g_eax);
        if (cycle.clear_on_success) lock_store(state+PC_PLAYER_EXCLUDE,0);
    }
    g_ebx=MEM32(sp-4); g_esi=MEM32(sp-8);
    g_esp=sp+4;
}

static uint32_t retained_flags(uint32_t target) {
    uint32_t flags=lock_word(target+PC_ACTOR_FLAGS);
    player_flags(FK_TEST,flags,FC_LOCK_LOST,0);
    return flags;
}

static FcLockIdentity retained_identity(uint32_t state,uint32_t target) {
    g_ecx=lock_word(target+PC_ACTOR_ID);
    g_edx=lock_word(state+PC_PLAYER_TARGET_ID);
    player_sub(g_ecx,g_edx);
    return (FcLockIdentity){g_ecx,g_edx};
}

static uint32_t retained_range(uint32_t actor,uint32_t state,uint32_t target) {
    g_ebx=actor; g_esi=0; g_edi=state;
    player_call(FC_ENTRY(fc_guest_lock_range),g_esp-32,4,actor,target,FC_LOCK_RADIUS,FC_LOCK_KEEP);
    player_test(g_eax);
    return g_eax;
}

void fc_guest_lock_retain(void) {
    static const FcLockProbe probe={retained_flags,retained_identity,retained_range};
    uint32_t sp=g_esp,actor=MEM32(sp+4),delta=MEM32(sp+8);
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_esi; MEM32(sp-12)=g_edi;
    uint32_t state=lock_word(actor+PC_ACTOR_PLAYER);
    g_edx=delta;
    for (unsigned j=0;j<FC_WEAPON_SLOTS;j++) {
        uint32_t timer=pc_weapon_cooldown(state,j);
        FcCooldownStep step=fc_cooldown_step(lock_word(timer),delta);
        g_ecx=step.remainder;
        if (step.advance) lock_store(timer,step.remainder);
        if (step.clamp) lock_store(timer,0);
    }
    uint32_t target=lock_word(state+PC_PLAYER_TARGET);
    g_eax=target;
    player_test(target);
    /* A lost lock leaves both the previous ID and the exclusion intact. */
    if (fc_lock_expired(&probe,actor,state,target)) lock_store(state+PC_PLAYER_TARGET,0);
    g_edi=MEM32(sp-12); g_esi=MEM32(sp-8); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
