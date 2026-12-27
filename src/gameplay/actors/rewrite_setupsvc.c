/* Actor initialization and interaction with the original PC records. */
#include "native_setupsvc.h"
#include "gameplay/player/camera_options.h"
#include "actor_dispatch_rules.h"
#include "gameplay/ai/sky_captain_mode.h"
#include "rewrite_hinge_frame.h"
#include "rewrite_component_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rewrite_teleport_layout.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "rewrite_actor_order.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/combat/native_health.h"
#include "actor_class.h"
#include "gameplay/physics/native_contact_bounds.h"
#include "gameplay/weapons/rewrite_pickup_layout.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "math/native_vector.h"
#include "rewrite_setupsvc_frame.h"

static inline void setup_end_trio(uint32_t f) {
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=f+16;
}

/* The inventory was selected before the weapon lookup. Difficulty belongs
   to the actor's current player, which may have changed during that call. */
static unsigned player_ammo_option(uint32_t actor) {
    uint32_t player=setupsvc_word(actor+PC_ACTOR_PLAYER);
    unsigned side=setupsvc_byte(player+PC_PLAYER_INDEX);
    uint32_t session=setupsvc_word(PC_SESSION);
    g_edx=side?fc_frame_low8(actor,side):session;
    g_ecx=setupsvc_word(pc_weapon_option(session,side));
    return g_ecx;
}

static FcSupplyScale scaled_capacity(uint32_t base,unsigned option) {
    FcSupplyScale scale=fc_supply_scale(base,option);
    if (option==FC_AMMO_QUARTER) g_edx=scale.increment;
    if (option==FC_AMMO_HALF) g_ecx=scale.increment;
    return scale;
}

static void setup_supply_capacity(unsigned option) {
    FcSupplyScale scale=scaled_capacity(g_eax,option);
    if (option==FC_AMMO_QUARTER || option==FC_AMMO_HALF)
        player_add(g_eax,scale.increment);
    g_eax=scale.scaled;
    g_esp+=4;
}

void fc_guest_supplycheck(void) {
    uint32_t sp=g_esp,definition=MEM32(sp+8);
    enum FcAmmoBank bank=MEM8(sp+12) ? FC_AMMO_BOOST : FC_AMMO_PRIMARY;
    g_eax=setupsvc_i16(pc_variant(definition,bank)+PC_VARIANT_CAPACITY);
    unsigned option=player_ammo_option(MEM32(sp+4));
    player_sub(option,3);
    if (option<=3) FC_SWITCH(0x459eb8+4*option);
    setup_supply_capacity(option);
}

void fc_guest_resume_supplycheck_0(void) { setup_supply_capacity(FC_AMMO_QUARTER); }
void fc_guest_resume_supplycheck_1(void) { setup_supply_capacity(FC_AMMO_HALF); }
void fc_guest_resume_supplycheck_2(void) { setup_supply_capacity(FC_AMMO_LIMIT); }
void fc_guest_resume_supplycheck_3(void) { setup_supply_capacity(FC_AMMO_NORMAL); }

typedef struct { uint32_t actor,inventory,slot,definition; } SupplyWeapon;

static SupplyWeapon supply_weapon(uint32_t frame,uint32_t site) {
    uint32_t sp=frame+12;
    fc_frame_save_ebx_esi_edi(sp);
    g_ebx=MEM32(sp+4);
    g_esi=setupsvc_word(g_ebx+PC_ACTOR_PLAYER);
    g_edi=MEM32(sp+8);
    g_eax=fc_frame_low8(g_eax,setupsvc_byte(pc_weapon_id(g_esi,g_edi)));
    SETUPSVC_INVOKE(frame,site,FC_ENTRY(fc_guest_firelookup),g_eax);
    return (SupplyWeapon){g_ebx,g_esi,g_edi,g_eax};
}

static int32_t pickup_capacity(uint32_t frame,SupplyWeapon weapon,enum FcAmmoBank bank) {
    /* PC fields can overlap these argument slots. Publish all four words
       before reading either the weapon capacity or the player option. */
    MEM32(frame-4)=bank;
    MEM32(frame-8)=weapon.definition;
    MEM32(frame-12)=weapon.actor;
    MEM32(frame-16)=RECOMP_RETADDR;
    uint32_t base=setupsvc_i16(pc_variant(weapon.definition,bank)+PC_VARIANT_CAPACITY);
    unsigned option=player_ammo_option(weapon.actor);
    FcSupplyScale capacity=scaled_capacity(base,option);
    player_add(frame-12,12);
    return (int32_t)capacity.scaled;
}

/* The first activation swaps the two descriptor fields before scaling. */
void fc_guest_supplycount(void) {
    uint32_t frame=g_esp-12;
    SupplyWeapon weapon=supply_weapon(frame,0x459e09);
    uint32_t slot=pc_ammo(weapon.inventory,weapon.slot,FC_AMMO_BOOST);
    uint32_t old=setupsvc_half(slot);
    fc_frame_cmp16(old,0);
    if (fc_ready_bank((int16_t)old)==FC_AMMO_PRIMARY) {
        uint32_t variant=pc_variant(weapon.definition,FC_AMMO_BOOST);
        unsigned burst=setupsvc_byte(variant+PC_VARIANT_BURST);
        setupsvc_store8(pc_weapon_burst(weapon.inventory,weapon.slot),burst);
        uint32_t first=setupsvc_word(weapon.definition+PC_WEAPON_DESCRIPTOR_A);
        uint32_t last=setupsvc_word(weapon.definition+PC_WEAPON_DESCRIPTOR_B);
        setupsvc_store(weapon.definition+PC_WEAPON_DESCRIPTOR_B,first);
        setupsvc_store(weapon.definition+PC_WEAPON_DESCRIPTOR_A,last);
        g_ecx=first;
        g_edx=last;
    }
    int32_t capacity=pickup_capacity(frame,weapon,FC_AMMO_BOOST);
    setupsvc_store16(slot,capacity);
    g_eax=capacity;
    setup_end_trio(frame);
}

void fc_guest_supplyrefill(void) {
    uint32_t frame=g_esp-12;
    SupplyWeapon weapon=supply_weapon(frame,0x459ee9);
    int32_t capacity=pickup_capacity(frame,weapon,FC_AMMO_PRIMARY);
    uint32_t slot=pc_ammo(weapon.inventory,weapon.slot,FC_AMMO_PRIMARY);
    int16_t current=(int16_t)setupsvc_half(slot);
    int32_t amount=(int32_t)MEM32(frame+24);
    FcAmmoRefill refill=fc_ammo_refill(current,capacity,amount);

    /* A negative refill skips the intermediate store. The return byte
       reports whether the slot was full on entry, even for an add of 0. */
    if (refill.add) setupsvc_store16(slot,refill.subtotal);
    if (refill.fill) setupsvc_store16(slot,capacity);
    g_eax=fc_frame_low8(capacity,refill.already_full);
    g_ecx=refill.add ? (uint32_t)refill.subtotal : fc_frame_low16(g_ecx,current);
    g_edx=refill.already_full ? (uint32_t)current : (uint32_t)amount;
    if (refill.already_full) player_sub(current,capacity);
    else setup_test8(0,0);
    setup_end_trio(frame);
}

void fc_guest_markerinit(void) {
    uint32_t sp=g_esp,f=sp-12;
    g_eax=MEM32(sp+16);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+8);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+12);
    SETUPSVC_INVOKE(f,0x431024,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_edi,g_eax);
    uint32_t marker=g_esi;
    setupsvc_store(marker+36,setupsvc_word(marker+36)|0x20000d);
    g_ecx=setupsvc_word(g_edi+8);
    uint32_t mode=setupsvc_byte(g_ecx+36);
    setupsvc_store8(marker+161,1);
    setupsvc_store8(marker+160,mode);
    setupsvc_store8(marker+162,setupsvc_byte(g_ecx+38));
    setupsvc_store8(marker+163,setupsvc_byte(g_ecx+39));
    setupsvc_store(marker+164,setupsvc_word(g_ecx+40));
    for (unsigned i=0;i<8;i++) {
        setupsvc_store8(marker+168+i,setupsvc_byte(g_ecx+44+i));
        g_edx=setupsvc_word(g_ecx+52+4*i);
        setupsvc_store(marker+176+4*i,g_edx);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    setup_zero();
    g_esp=sp+4;
}

void fc_guest_sourcelookup(void) {
    g_ecx=MEM32(g_esp+4);
    uint32_t source=setupsvc_byte(g_ecx+32);
    g_eax=fc_frame_low8(g_eax,source);
    if (source && !(setupsvc_word(g_ecx+36)&0x40000)) {
        g_eax=setupsvc_word(PC_FX_AGGREGATES+4*source);
        player_test(g_eax);
        if (g_eax) {
            g_eax=fc_frame_low8(g_eax,setupsvc_byte(g_eax+1));
            g_esp+=4;
            return;
        }
    }
    g_eax=fc_frame_low8(g_eax,0);
    setup_test8(0,0);
    g_esp+=4;
}

void fc_guest_signaltick(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_eax=fc_frame_low8(g_eax,setupsvc_byte(g_ecx+160));
    setup_test8(g_eax,1);
    if (g_eax&1) {
        g_edx=setupsvc_word(PC_RADIO_FRAME);
        int seen=g_eax&2,same=0;
        if (seen && g_edx) {
            uint32_t id=setupsvc_i16(g_ecx+164);
            same=id==setupsvc_word(PC_RADIO_STREAM);
        }
        enum FcSurfaceAction action=fc_video_surface_action(seen,g_edx!=0,same);
        if (action==FC_SURFACE_EXPIRE) {
            g_edx=setupsvc_word(g_ecx+36)&~8u;
            g_eax&=~3u;
            setupsvc_store16(g_ecx+164,-10);
            setupsvc_store8(g_ecx+160,g_eax);
            setupsvc_store(g_ecx+36,g_edx);
            uint32_t count=setupsvc_word(0x511c10);
            setupsvc_store(0x511c10,count-1);
            player_flags(FK_DEC,count,1,0);
        } else if (action==FC_SURFACE_SHOW) {
            g_eax|=2;
            setup_test8(g_eax,g_eax);
            setupsvc_store8(g_ecx+160,g_eax);
        } else player_test(0);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

#include "gameplay/combat/rewrite_impact_layout.h"

/* Relative to the two saved registers. The team mask rewrites the
   caller's target word before the common comparison reads its low half. */
enum {
    PC_USE_TARGET=16, PC_USE_ACTOR=20, PC_USE_REQUEST=24,
    PC_USE_PLAYER_BLOCK=64, /* u32 on the player's private record */
    PC_USE_BRANCHES=0x41e6b8
};

static void setup_match_return(int allowed) {
    g_eax=fc_frame_low8(g_eax,allowed);
    if (!allowed) setup_test8(0,0);
    g_esi=MEM32(g_esp);
    g_ebx=MEM32(g_esp+4);
    g_esp+=12;
}

static uint32_t setup_use_occupant(unsigned slot) {
    g_eax=pc_order_player(slot);
    return setupsvc_word(g_eax);
}

static int setup_use_blocked(unsigned slot) {
    g_ecx=setup_use_occupant(slot);
    if (!g_ecx) return 0;
    g_ecx=setupsvc_word(g_ecx+PC_ACTOR_PLAYER);
    return setupsvc_word(g_ecx+PC_USE_PLAYER_BLOCK)!=0;
}

static int setup_match_players(void) {
    static const FcUsePlayers players={setup_use_occupant,setup_use_blocked};
    int16_t target=(int16_t)MEM16(g_esp+PC_USE_TARGET);
    g_eax=(uint32_t)target;
    if (!fc_use_matches(g_ecx,target)) return 0;
    /* Reload just the request byte into the sign-extended target. */
    g_eax=fc_frame_low8(g_eax,MEM8(g_esp+PC_USE_REQUEST));
    setup_test8(g_eax,g_eax);
    if (!fc_use_checks_players(g_eax)) return 1;
    g_ebx=fc_frame_low8(g_ebx,setupsvc_byte(g_edx+PC_ACTOR_CLASS));
    if (!fc_use_players_ready(g_edx,(uint8_t)g_ebx,&players)) return 0;
    /* The completed scan leaves its cursor one past player two. */
    g_eax=PC_CAPTAIN_ACTOR;
    player_sub(g_eax,PC_CAPTAIN_ACTOR);
    return 1;
}

static uint8_t setup_use_source_class(void) {
    g_eax=setupsvc_word(g_eax+PC_FLIGHT_SOURCE);
    if (!g_eax) return 0;
    uint8_t type=setupsvc_byte(g_eax+PC_ACTOR_CLASS);
    fc_frame_cmp8(type,FC_CLASS_PLAYER_PROXY);
    return type;
}

static int setup_match_actor(enum FcUseCondition condition) {
    switch (condition) {
    case FC_USE_PROXY_AS_PLAYER:
        g_ecx=fc_use_class_with_proxy(setupsvc_byte(g_edx+PC_ACTOR_CLASS));
        break;
    case FC_USE_CLASS:
        g_ecx=setupsvc_byte(g_edx+PC_ACTOR_CLASS);
        break;
    case FC_USE_NUMBER:
        /* Even a rejected part publishes its unsigned number. */
        g_eax=fc_frame_low8(g_eax,setupsvc_byte(g_edx+PC_ACTOR_CLASS));
        g_ecx=setupsvc_half(g_edx+PC_ACTOR_NUMBER);
        if (!fc_use_accepts_number((uint8_t)g_eax)) return 0;
        break;
    case FC_USE_GROUP:
        g_ecx=setupsvc_byte(g_edx+PC_ACTOR_GROUP);
        break;
    case FC_USE_TEAM:
    case FC_USE_TEAM_MASK:
        g_ecx=setupsvc_byte(g_edx+PC_ACTOR_TEAM);
        if (condition==FC_USE_TEAM_MASK)
            MEM32(g_esp+PC_USE_TARGET)=fc_use_team_mask(MEM32(g_esp+PC_USE_TARGET),g_ecx);
        break;
    case FC_USE_PROXY_SHOT:
        /* Resumed shots take the actor from the argument again. */
        g_eax=MEM32(g_esp+PC_USE_ACTOR);
        return fc_use_proxy_shot(setupsvc_byte(g_eax+PC_ACTOR_CLASS),setup_use_source_class);
    case FC_USE_REQUEST:
        g_ecx=MEM32(g_esp+PC_USE_REQUEST);
        break;
    }
    return setup_match_players();
}

static void setup_use(enum FcUseCondition condition) {
    setup_match_return(setup_match_actor(condition));
}

void fc_guest_allowuse(void) {
    uint8_t code=MEM8(g_esp+4);
    g_eax=(uint32_t)code-1;
    g_edx=MEM32(g_esp+12);
    MEM32(g_esp-4)=g_ebx;
    MEM32(g_esp-8)=g_esi;
    g_esp-=8;
    if (g_eax<8) FC_SWITCH(PC_USE_BRANCHES+4*g_eax);
    setup_use(fc_use_condition(code));
}

void fc_guest_resume_allowuse_0(void) { setup_use(FC_USE_PROXY_AS_PLAYER); }
void fc_guest_resume_allowuse_1(void) { setup_use(FC_USE_CLASS); }
void fc_guest_resume_allowuse_2(void) { setup_use(FC_USE_NUMBER); }
void fc_guest_resume_allowuse_3(void) { setup_use(FC_USE_GROUP); }
void fc_guest_resume_allowuse_4(void) { setup_use(FC_USE_TEAM); }
void fc_guest_resume_allowuse_5(void) { setup_use(FC_USE_TEAM_MASK); }
void fc_guest_resume_allowuse_6(void) { setup_use(FC_USE_PROXY_SHOT); }
void fc_guest_resume_allowuse_7(void) { setup_use(FC_USE_REQUEST); }
/* The last continuation already holds the comparison value in ECX. */
void fc_guest_resume_allowuse_8(void) { setup_match_return(setup_match_players()); }

enum {
    PC_RIG_CADENCE=160, PC_RIG_TARGET=PC_RIG_CADENCE+PC_CADENCE_TARGET,
    PC_RIG_TARGET_ID=PC_RIG_CADENCE+PC_CADENCE_TARGET_ID,
    PC_RIG_CHARGES=PC_RIG_CADENCE+PC_CADENCE_CHARGES,
    PC_RIG_ACTION_FLAGS=280, PC_RIG_SAVED_NUMBER=286,
    PC_RIG_SAVED_TARGET=312, PC_RIG_SAVED_ID=316,
    PC_RIG_MODE=351, PC_RIG_POLICY=352
};

static int setup_accept_attacker(enum FcRigSlot slot) {
    g_eax=setupsvc_word(g_esi+(slot==FC_RIG_SAVED?PC_RIG_SAVED_TARGET:PC_RIG_TARGET));
    player_test(g_eax);
    if (!g_eax) return fc_rig_priority(slot,0,0,0).accept;
    uint8_t attacker=setupsvc_byte(g_edi+PC_ACTOR_DAMAGE_KIND);
    uint8_t incumbent=setupsvc_byte(g_eax+PC_ACTOR_DAMAGE_KIND);
    FcRigPriority priority=fc_rig_priority(slot,1,attacker,incumbent);
    g_ecx=fc_frame_low8(g_ecx,priority.attacker);
    g_edx=fc_frame_low8(g_edx,priority.incumbent);
    fc_frame_cmp8(g_edx,g_ecx);
    return priority.accept;
}

static void setup_rig_retreat(uint32_t f) {
    SETUPSVC_INVOKE(f,0x41b9e3,FC_ENTRY(fc_guest_patrolpolicy),g_esi,1,g_edi);
    /* Sample the flags and attacker again after the action. The saved
       number loses its tag, but the paired identity keeps all 32 bits. */
    uint32_t flags=setupsvc_word(g_esi+PC_RIG_ACTION_FLAGS);
    setupsvc_store8(g_esi+PC_RIG_MODE,FC_RIG_RETREAT_MODE);
    g_eax=fc_rig_retreat_flags(flags);
    setupsvc_store(g_esi+PC_RIG_ACTION_FLAGS,g_eax);
    g_ecx=fc_frame_low16(g_ecx,setupsvc_half(g_edi+PC_ACTOR_NUMBER));
    fc_frame_test32(g_ecx,0x7fff);
    g_ecx&=0x7fff;
    setupsvc_store(g_esi+PC_RIG_SAVED_TARGET,g_edi);
    setupsvc_store16(g_esi+PC_RIG_SAVED_NUMBER,g_ecx);
    g_edx=setupsvc_word(g_edi+PC_ACTOR_ID);
    setupsvc_store(g_esi+PC_RIG_SAVED_ID,g_edx);
    SETUPSVC_INVOKE(f,0x41ba29,FC_ENTRY(fc_guest_resetpair),g_esi);
}

static void setup_attacker(uint32_t f) {
    player_test(g_esi);
    if (!g_esi) return;
    g_ecx=fc_frame_low16(g_ecx,setupsvc_half(g_esi+PC_ACTOR_HEALTH));
    int16_t health=(int16_t)g_ecx;
    player_flags(FK_NARROW(FK_TEST,16),g_ecx<<16,g_ecx<<16,0);
    if (!fc_rig_can_react(health)) return;
    g_edi=MEM32(f+16);
    player_test(g_edi);
    if (!g_edi) return;
    g_eax=setupsvc_word(g_edi+PC_ACTOR_ID);
    player_test(g_eax);
    if ((int32_t)g_eax<0) return;
    g_eax=fc_frame_low8(g_eax,setupsvc_byte(g_edi+PC_ACTOR_TEAM));
    g_edx=fc_frame_low8(g_edx,setupsvc_byte(g_esi+PC_ACTOR_TEAM));
    fc_frame_cmp8(g_eax,g_edx);
    if ((uint8_t)g_eax==(uint8_t)g_edx) return;
    uint32_t charges=setupsvc_half(g_esi+PC_RIG_CHARGES);
    fc_frame_cmp16(charges,0);
    if (!charges) return;
    uint8_t mode=setupsvc_byte(g_esi+PC_RIG_MODE);
    g_eax=fc_frame_low8(g_eax,mode);
    /* Mode four keeps its target either way. Only an empty slot
       continues to the policy read and the final mode comparison. */
    if (mode==FC_RIG_HOLD_TARGET_MODE) {
        g_edx=setupsvc_word(g_esi+PC_RIG_TARGET);
        player_test(g_edx);
        if (g_edx) return;
    }
    uint8_t policy=setupsvc_byte(g_esi+PC_RIG_POLICY);
    FcRigResponse response=fc_rig_response(health,mode,policy);
    if (response.action==FC_RIG_RETREAT) {
        fc_frame_cmp8(mode,FC_RIG_RETREAT_MODE);
        if (response.check==FC_RIG_NO_CHECK || setup_accept_attacker(response.check))
            setup_rig_retreat(f);
        return;
    }
    setup_test8(mode,mode);
    if (response.action==FC_RIG_ENGAGE) {
        SETUPSVC_INVOKE(f,0x41ba3c,FC_ENTRY(fc_guest_patrolpolicy),g_esi,1,g_edi);
        return;
    }
    fc_frame_cmp8(mode,1);
    if (response.action!=FC_RIG_RETARGET || !setup_accept_attacker(response.check)) return;
    setupsvc_store(g_esi+PC_RIG_TARGET,g_edi);
    g_eax=setupsvc_word(g_edi+PC_ACTOR_ID);
    setupsvc_store(g_esi+PC_RIG_TARGET_ID,g_eax);
}

void fc_guest_rigevent(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=MEM32(sp+4);
    setup_attacker(sp-8);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_rigtouch(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+16);
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=MEM32(sp+12);
    g_edi=MEM32(sp+8);
    SETUPSVC_INVOKE(sp-8,0x41bc46,FC_ENTRY(fc_guest_encounter),g_ecx,g_edi,g_esi,g_eax);
    /* Targeting always receives the original actor pair. */
    SETUPSVC_INVOKE(sp-8,0x41bc50,FC_ENTRY(fc_guest_rigevent),g_edi,g_esi);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static int setup_pickup_contact(uint32_t item,uint32_t player) {
    uint32_t x=setupsvc_word(player+PC_ACTOR_X);
    uint32_t y=setupsvc_word(player+PC_ACTOR_Y);
    uint32_t z=setupsvc_word(player+PC_ACTOR_Z);
    x=setupsvc_word(item+PC_ACTOR_X)-x;
    g_ecx=setupsvc_word(item+PC_ACTOR_Y)-y;
    g_edi=setupsvc_word(item+PC_ACTOR_Z)-z;
    g_edx=setupsvc_word(item+PC_PICKUP_EXTENT_X);
    if (!fc_inside_extent(x,g_edx)) return 0;
    g_ecx=fc_magnitude32(g_ecx);
    if ((int32_t)g_ecx>=(int32_t)setupsvc_word(item+PC_PICKUP_EXTENT_Y)) return 0;
    g_edi=fc_magnitude32(g_edi);
    g_eax=setupsvc_word(item+PC_PICKUP_EXTENT_Z);
    player_sub(g_edi,g_eax);
    return (int32_t)g_edi<(int32_t)g_eax;
}

void fc_guest_itemapply(void) {
    uint32_t sp=g_esp,f=sp-12;
    fc_frame_save_ebx_esi_edi(sp);
    g_ebx=MEM32(sp+8);
    if (setupsvc_byte(g_ebx+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY) g_ebx=setupsvc_word(g_ebx+PC_PROXY_OWNER);
    if (setupsvc_byte(g_ebx+PC_ACTOR_CLASS)==FC_CLASS_PLAYER) {
        g_esi=MEM32(sp+4);
        if (setup_pickup_contact(g_esi,g_ebx)) {
            g_edx=setupsvc_word(g_esi+PC_PICKUP_PAYLOAD);
            g_eax=g_esi+PC_PICKUP_PERIOD;
            g_ecx=g_esi+PC_PICKUP_ELAPSED;
            SETUPSVC_INVOKE(f,0x41e92a,FC_ENTRY(fc_guest_itemaward),g_ebx,g_edx,UINT32_MAX,g_ecx,g_eax);
            /* The reward can change the payload. Check retirement afterward. */
            g_eax=setupsvc_word(g_esi+PC_PICKUP_PAYLOAD);
            fc_frame_test32(g_eax,FC_PICKUP_ONCE);
            if (g_eax&FC_PICKUP_ONCE) SETUPSVC_INVOKE(f,0x41e940,FC_ENTRY(fc_guest_retireactor),g_esi);
        }
    }
    setup_zero();
    setup_end_trio(f);
}

void fc_guest_itemnotify(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(f)=g_edi;
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    uint32_t x=setupsvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
    uint32_t z=setupsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    g_ebx=setupsvc_word(g_edi+PC_ACTOR_BOUND_CENTER);
    uint32_t dx=x-g_ebx;
    uint32_t dz=z-setupsvc_word(g_edi+PC_ACTOR_BOUND_CENTER+8);
    /* Preserve the diagonal estimator's scratch words for both callbacks. */
    uint32_t ax=fc_magnitude32(dx),az=fc_magnitude32(dz);
    uint32_t small=(int32_t)ax<(int32_t)az?ax:az;
    uint32_t large=(int32_t)ax<(int32_t)az?az:ax;
    if ((int32_t)small>(int32_t)fc_asr32(large,1)) {
        g_ebx=small<<5;
        g_ebp=large+g_ebx;
    }
    FcApproximation range=fc_distance2(dx,dz);
    g_ecx=range.major;
    g_edx=range.minor;
    g_eax=range.major+range.correction;
    player_sub(g_eax,FC_PICKUP_NOTIFY_RANGE);
    if ((int32_t)g_eax<FC_PICKUP_NOTIFY_RANGE) {
        uint32_t payload=setupsvc_word(g_esi+PC_PICKUP_PAYLOAD);
        fc_frame_test32(payload,FC_PICKUP_HEALTH);
        if (payload&FC_PICKUP_HEALTH) SETUPSVC_INVOKE(f,0x41eb87,FC_ENTRY(fc_guest_recoveryturn),g_edi);
        payload=setupsvc_word(g_esi+PC_PICKUP_PAYLOAD);
        fc_frame_test32(payload,FC_PICKUP_ONCE);
        if (payload&FC_PICKUP_ONCE) SETUPSVC_INVOKE(f,0x41eb9c,FC_ENTRY(fc_guest_retireactor),g_esi);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    g_esp=sp+4;
}

static int setup_award_due(uint32_t f) {
    if (MEM32(f+PC_AWARD_IMMEDIATE)) return 1;
    g_edi=MEM32(f+PC_AWARD_ELAPSED);
    g_eax=setupsvc_word(PC_MISSION_DELTA);
    g_edx=MEM32(f+PC_AWARD_PERIOD);
    g_ecx=setupsvc_word(g_edi)+g_eax;
    setupsvc_store(g_edi,g_ecx);
    g_esi=setupsvc_word(g_edx);
    player_sub(g_ecx,g_esi);
    FcPickupStep step=fc_pickup_step(g_ecx,g_esi);
    if (!step.due) return 0;
    MEM32(f+PC_AWARD_COUNT)=step.count;
    g_edx=g_esi?step.remaining:0;
    g_ecx=step.remaining;
    setupsvc_store(g_edi,g_ecx);
    return 1;
}

static void setup_award_health(uint32_t f) {
    FcHealthAward award;
    if (MEM32(f+PC_AWARD_IMMEDIATE)) {
        FcPickupAmount amount=fc_pickup_amount(1,g_ebp,0);
        int32_t maximum=(int32_t)setupsvc_i16(g_esi+PC_ACTOR_MAX_HEALTH);
        if (amount.full_health) {
            /* Full refill skips the first read of current health. */
            award=(FcHealthAward){maximum,maximum};
            player_test(g_ebp);
        } else {
            int32_t current=(int32_t)setupsvc_i16(g_esi+PC_ACTOR_HEALTH);
            award=fc_health_award(current,maximum,amount.health);
            g_ecx=(uint32_t)award.proposed;
            player_sub(g_ecx,(uint32_t)maximum);
        }
    } else {
        g_ecx=setupsvc_i16(g_esi+PC_ACTOR_HEALTH);
        g_edx=MEM32(f+PC_AWARD_COUNT);
        FcPickupAmount amount=fc_pickup_amount(0,g_ebp,g_edx);
        int32_t current=(int32_t)g_ecx;
        g_ecx=setupsvc_i16(g_esi+PC_ACTOR_MAX_HEALTH);
        award=fc_health_award(current,(int32_t)g_ecx,amount.health);
        player_sub((uint32_t)award.proposed,g_ecx);
    }
    uint32_t health=(uint32_t)award.applied;
    g_edi=setupsvc_i16(g_esi+PC_ACTOR_HEALTH);
    setupsvc_store16(g_esi+PC_ACTOR_HEALTH,health);
    g_eax=setupsvc_word(g_esi+PC_ACTOR_PLAYER);
    SETUPSVC_INVOKE(f,0x41ea39,FC_ENTRY(fc_guest_meterupdate),g_eax,0,health);
    g_eax=fc_frame_low8(g_eax,setupsvc_byte(g_esi+PC_ACTOR_BANDS));
    setup_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        uint32_t flags=setupsvc_word(g_esi+PC_ACTOR_FLAGS);
        fc_frame_test32(flags,FC_ACTOR_SKIP_BANDS);
        if (!(flags&FC_ACTOR_SKIP_BANDS)) SETUPSVC_INVOKE(f,0x41ea53,FC_ENTRY(fc_guest_healthrefresh),g_esi,g_edi);
    }
    g_eax=MEM32(f+PC_AWARD_PAYLOAD);
}

static uint32_t setup_award_payload(void *context) {
    uint32_t f=*(const uint32_t *)context;
    return MEM32(f+PC_AWARD_PAYLOAD);
}

static void setup_award_supply(void *context,enum FcAmmoBank bank,unsigned slot,unsigned remaining) {
    uint32_t f=*(const uint32_t *)context;
    g_ebx=remaining;
    g_edi=slot;
    if (bank==FC_AMMO_PRIMARY) {
        uint32_t immediate=MEM32(f+PC_AWARD_IMMEDIATE),periods=0;
        g_eax=immediate;
        player_test(g_eax);
        if (!immediate) periods=g_eax=MEM32(f+PC_AWARD_COUNT);
        FcPickupAmount amount=fc_pickup_amount(immediate,g_ebp,periods);
        SETUPSVC_INVOKE(f,0x41eaba,FC_ENTRY(fc_guest_supplyrefill),g_esi,g_edi,amount.ammo,1);
    } else {
        setup_test8(g_ebx,1);
        SETUPSVC_INVOKE(f,0x41eadf,FC_ENTRY(fc_guest_supplycount),g_esi,g_edi);
    }
}

static void setup_personal_awards(uint32_t f) {
    FcPickupTimers timers=fc_pickup_timers(g_eax);
    if (timers.blink) {
        g_ecx=setupsvc_word(g_esi+PC_ACTOR_PLAYER);
        setupsvc_store16(g_ecx+PC_PLAYER_BLINK,timers.blink);
    }
    if (timers.protection) {
        g_edx=setupsvc_word(g_esi+PC_ACTOR_PLAYER);
        setupsvc_store16(g_edx+PC_PLAYER_PROTECTION,timers.protection);
    }
    FcPickupSupplies supplies={&f,setup_award_payload,setup_award_supply};
    g_edi=fc_pickup_supplies(g_eax,&supplies);
    g_ebx=MEM32(f+PC_AWARD_CURSOR);
}

static void setup_award_player(uint32_t f) {
    int collector=g_esi==MEM32(f+PC_AWARD_RECIPIENT);
    int32_t players=collector?0:(int32_t)setupsvc_word(PC_PLAYER_COUNT);
    uint32_t mode=0;
    if (fc_pickup_can_share(players)) {
        g_eax=setupsvc_word(PC_SESSION);
        mode=g_ecx=setupsvc_word(g_eax+PC_SESSION_MODE);
    }
    enum FcPickupRecipient recipient=fc_pickup_recipient(collector,players,mode);
    if (recipient==FC_PICKUP_NONE) return;
    g_eax=MEM32(f+PC_AWARD_PAYLOAD);
    if (g_eax&FC_PICKUP_HEALTH) setup_award_health(f);
    /* Check the collector again after any health callbacks. */
    if (g_esi==MEM32(f+PC_AWARD_RECIPIENT)) setup_personal_awards(f);
}

static void setup_award_players(uint32_t f) {
    g_eax=MEM32(f+PC_AWARD_ACTOR);
    MEM32(f+PC_AWARD_RECIPIENT)=g_eax;
    if (setupsvc_byte(g_eax+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY) {
        g_eax=setupsvc_word(g_eax+PC_PROXY_OWNER);
        MEM32(f+PC_AWARD_RECIPIENT)=g_eax;
        player_test(g_eax);
        if (!g_eax) return;
    }
    g_ebp=MEM32(f+PC_AWARD_AMOUNT);
    g_ebx=PC_PLAYER_ACTORS;
    MEM32(f+PC_AWARD_CURSOR)=g_ebx;
    do {
        g_esi=setupsvc_word(g_ebx);
        if (g_esi) setup_award_player(f);
        g_ebx+=4;
        MEM32(f+PC_AWARD_CURSOR)=g_ebx;
    } while (g_ebx<PC_CAPTAIN_ACTOR);
    player_sub(g_ebx,PC_CAPTAIN_ACTOR);
}

void fc_guest_itemaward(void) {
    uint32_t sp=g_esp,f=sp-20;
    MEM32(f+PC_AWARD_IMMEDIATE)=MEM32(f+PC_AWARD_PAYLOAD)&FC_PICKUP_IMMEDIATE;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_ebp;
    MEM32(sp-16)=g_esi;
    MEM32(f)=g_edi;
    if (setup_award_due(f)) setup_award_players(f);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    g_ecx=MEM32(f+PC_AWARD_IMMEDIATE);
    g_esp=sp+4;
}

static int setup_directed_effect(uint32_t f) {
    g_eax=setupsvc_word(g_esi+140);
    if (!g_eax) return 0;
    fc_frame_test32(g_eax,0x3fffffff);
    g_eax&=0x3fffffff;
    SETUPSVC_INVOKE(f,0x41ba99,FC_ENTRY(fc_guest_find_actor_by_id),g_eax);
    if (!g_eax) return 0;
    uint32_t type=setupsvc_byte(g_eax+22);
    g_ecx=fc_frame_low8(g_ecx,type);
    if ((type!=1 && type!=18) || (setupsvc_word(g_esi+140)&0x40000000)) return 0;
    uint32_t packet=f+8;
    g_ecx=setupsvc_word(g_esi+92);
    MEM8(packet+73)=2;
    g_ecx-=setupsvc_word(g_eax+92);
    g_edx=setupsvc_word(g_esi+96);
    MEM32(packet+4)=g_ecx;
    g_edi=setupsvc_word(g_eax+96);
    g_ecx=setupsvc_word(g_esi+100);
    MEM32(packet+8)=g_edx-g_edi;
    uint32_t origin_z=setupsvc_word(g_eax+100);
    player_sub(g_ecx,origin_z);
    g_ecx-=origin_z;
    g_edx=packet+4;
    MEM32(packet+12)=g_ecx;
    SETUPSVC_INVOKE(f,0x41bafc,FC_ENTRY(fc_guest_normalize),g_edx);
    MEM16(packet+64)=50;
    return 1;
}

static void setup_effect_and_death(uint32_t f,int directed) {
    SETUPSVC_INVOKE(f,directed?0x41bb0c:0x41bb6f,FC_ENTRY(fc_guest_sourcelookup),g_esi);
    /* Only the low byte of the argument slot changes. The emitter
       receives the full word, including the actor pointer's high bytes. */
    MEM8(f+88)=(uint8_t)g_eax?(uint8_t)g_eax:91;
    setup_test8(g_eax,g_eax);
    if (directed) {
        g_ecx=MEM32(f+88);
        g_eax=f+8;
        SETUPSVC_INVOKE(f,0x41bb30,FC_ENTRY(fc_guest_effectrequest),g_esi,g_ecx,g_eax,0,0);
        setupsvc_store8(g_esi+32,0);
    } else {
        g_edx=MEM32(f+88);
        setupsvc_store8(g_esi+32,0);
        SETUPSVC_INVOKE(f,0x41bb94,FC_ENTRY(fc_guest_effectrequest),g_esi,g_edx,0,0,0);
    }
    SETUPSVC_INVOKE(f,directed?0x41bb41:0x41bba1,FC_ENTRY(fc_guest_actorend),g_esi,1,1);
}

static void setup_terminal_animation(uint32_t f) {
    g_eax=(setupsvc_byte(g_esi+25)>>3)&30;
    if (g_eax<2) {
        g_edx=0u-4*setupsvc_i16(g_esi+30);
        g_ecx=setupsvc_i16(g_esi+28);
        player_sub(g_ecx,g_edx);
        if ((int32_t)g_ecx<=(int32_t)g_edx) {
            setup_effect_and_death(f,0);
            return;
        }
    }
    if (g_eax==8) {
        g_ecx=setupsvc_word(g_esi+36)|1;
        player_test(g_ecx);
        setupsvc_store(g_esi+36,g_ecx);
        setupsvc_store8(g_esi+351,7);
        SETUPSVC_INVOKE(f,0x41bbcc,FC_ENTRY(fc_guest_modelrequest),g_esi,42);
        SETUPSVC_INVOKE(f,0x41bbe0,FC_ENTRY(fc_guest_effectrequest),g_esi,210,0,0,0);
        return;
    }
    if (g_eax==4) {
        g_edi=65;
        player_sub(g_eax,4);
        setupsvc_call(0x41bbf3,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_eax&=3;
        if (g_eax==0) {
            player_sub(0,0);
            g_edi=66;
        } else {
            player_flags(FK_DEC,g_eax,1,0);
            if (--g_eax==0) g_edi=68;
        }
        SETUPSVC_INVOKE(f,0x41bc11,FC_ENTRY(fc_guest_modelrequest),g_esi,g_edi);
    } else player_sub(g_eax,8);
    SETUPSVC_INVOKE(f,0x41bc1e,FC_ENTRY(fc_guest_patrolpolicy),g_esi,7,0);
}

void fc_guest_rigstop(void) {
    uint32_t sp=g_esp,f=sp-84;
    MEM32(f+4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    if (setup_directed_effect(f)) setup_effect_and_death(f,1);
    else setup_terminal_animation(f);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    player_add(sp-76,76);
    g_esp=sp+4;
}

void fc_guest_riginit(void) {
    uint32_t sp=g_esp,f=sp-8;
    g_eax=MEM32(sp+16);
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+8);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+12);
    SETUPSVC_INVOKE(f,0x41acb6,FC_ENTRY(fc_guest_animated_actor_method),g_ecx,g_esi,g_edi,g_eax);
    g_edx=g_esi+200;
    setupsvc_store8(g_esi+350,0);
    SETUPSVC_INVOKE(f,0x41acd2,FC_ENTRY(fc_guest_clip_select),g_edx,0,1,0);
    uint32_t profile=g_eax=setupsvc_word(g_edi+8);
    g_edi=fc_frame_low16(g_edi,setupsvc_half(g_esi+170));
    setupsvc_store8(g_esi+352,setupsvc_byte(profile+79));
    setupsvc_store8(g_esi+351,setupsvc_byte(profile+72));
    setupsvc_store8(g_esi+354,0);
    uint32_t policy=setupsvc_byte(profile+73)|1;
    setup_test8(policy,policy);
    setupsvc_store8(g_esi+355,policy);
    setupsvc_store8(g_esi+356,setupsvc_byte(profile+74));
    setupsvc_store8(g_esi+357,setupsvc_byte(profile+75));
    g_edx=fc_frame_low8(g_edx,setupsvc_byte(profile+76));
    g_ecx=fc_frame_low16(g_ecx,setupsvc_half(g_esi+268));
    setupsvc_store8(g_esi+358,g_edx);
    g_eax=fc_frame_low8(g_eax,setupsvc_byte(profile+78));
    setupsvc_store16(g_esi+344,g_ecx);
    setupsvc_store8(g_esi+359,g_eax);
    setupsvc_call(0x41ad3b,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);

    /* Each actor starts with its timer offset by one random draw. */
    g_ecx=(uint32_t)((int16_t)g_edi>>1);
    g_edx=g_ecx?g_eax%g_ecx:0;
    g_eax=g_ecx?g_eax/g_ecx:0;
    uint32_t mode=setupsvc_byte(g_esi+351);
    g_eax=fc_frame_low8(g_eax,mode);
    setupsvc_store16(g_esi+346,g_edi-g_edx);
    fc_frame_cmp8(mode,3);
    if (!mode || mode==3) {
        if (!(setupsvc_byte(g_esi+352)&1)) {
            int16_t speed=(int16_t)setupsvc_half(g_esi+268);
            setupsvc_store16(g_esi+268,speed>>2);
        }
        uint32_t limit=setupsvc_half(g_esi+268);
        g_eax=fc_frame_low16(g_eax,limit);
        uint32_t current=setupsvc_half(g_esi+270);
        fc_frame_cmp16(current,limit);
        if ((int16_t)current>(int16_t)limit) setupsvc_store16(g_esi+270,limit);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_esp=sp+4;
}

/* The first two layer selectors are special sentinels. */
static inline void setup_layer(uint32_t selector) {
    if (!selector) {
        setup_reject();
    } else if (selector==1) {
        player_sub(1,1);
        g_eax=UINT32_MAX-1;
    } else {
        player_sub(selector,2);
        g_eax=selector-2;
    }
}

void fc_guest_iteminit(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    g_eax=MEM32(sp+12);
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+8);
    SETUPSVC_INVOKE(f,0x41e6f3,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_edi,g_eax);
    g_edi=setupsvc_word(g_edi+8);
    int32_t largest=(int32_t)setupsvc_i16(g_edi+PC_PICKUP_DEF_EXTENTS);
    for (unsigned i=1;i<3;i++) {
        int32_t side=(int32_t)setupsvc_i16(g_edi+PC_PICKUP_DEF_EXTENTS+2*i);
        if (side>largest) largest=side;
    }
    if (!setupsvc_word(g_esi+PC_ACTOR_MODEL)) {
        setupsvc_store16(g_esi+PC_PICKUP_MAX_EXTENT,largest);
        setupsvc_store(g_esi+PC_PICKUP_WORLD_EXTENT,(uint32_t)largest<<4);
    }
    setupsvc_store(g_esi+PC_PICKUP_FILTER,setupsvc_byte(g_edi+PC_PICKUP_DEF_FILTER));
    setupsvc_store16(g_esi+PC_PICKUP_FILTER_VALUE,setupsvc_half(g_edi+PC_PICKUP_DEF_FILTER_VALUE));
    setupsvc_store(g_esi+PC_PICKUP_PAYLOAD,setupsvc_word(g_edi+PC_PICKUP_DEF_PAYLOAD));
    for (unsigned i=0;i<3;i++) {
        uint32_t extent=setupsvc_i16(g_edi+PC_PICKUP_DEF_EXTENTS+2*i);
        setupsvc_store(g_esi+PC_PICKUP_EXTENT_X+4*i,extent<<4);
    }
    FcPickupPeriod period=fc_pickup_period(setupsvc_word(g_edi+PC_PICKUP_DEF_RATE));
    MEM32(sp+12)=period.scale;
    g_edx=period.product&0xffff0000u;
    setupsvc_store(g_esi+PC_PICKUP_PERIOD,period.ticks);
    if (period.clamp) setupsvc_store(g_esi+PC_PICKUP_PERIOD,1);
    setupsvc_store(g_esi+PC_PICKUP_ELAPSED,0);
    setup_layer(setupsvc_i8(g_edi+PC_PICKUP_DEF_LAYER));
    g_ecx=g_esi+PC_ACTOR_X;
    SETUPSVC_INVOKE(f,0x41e7fc,FC_ENTRY(fc_guest_floorshift),g_ecx,g_eax);
    setupsvc_store(g_esi+PC_ACTOR_Y,g_eax+(setupsvc_i16(g_edi+PC_PICKUP_DEF_HEIGHT)<<4));
    setupsvc_store(g_esi+PC_ACTOR_FLAGS,setupsvc_word(g_esi+PC_ACTOR_FLAGS)|0x800001);
    uint32_t facing=setupsvc_half(g_edi+PC_PICKUP_DEF_HEADING);
    if ((int16_t)facing>=0) {
        g_eax=fc_frame_low16(g_eax,facing);
        player_flags(FK_NARROW(FK_TEST,16),facing<<16,facing<<16,0);
        g_ecx=g_esi+PC_ACTOR_BASIS;
        g_edx=facing;
        SETUPSVC_INVOKE(f,0x41e831,FC_ENTRY(fc_guest_worldbasis),g_edx,0,0,g_ecx);
        setupsvc_store(g_esi+PC_PICKUP_ROTATION,0);
    } else {
        int32_t rate=(int32_t)setupsvc_i16(g_edi+PC_PICKUP_DEF_ROTATION)*16;
        setupsvc_store16(g_esi+PC_PICKUP_HEADING,0);
        g_edx=fc_shift_signed((uint32_t)(rate/218),4);
        setupsvc_store(g_esi+PC_PICKUP_ROTATION,g_edx);
    }
    g_ecx=setupsvc_word(g_esi+PC_PICKUP_FILTER);
    g_eax=1;
    player_sub(g_ecx,1);
    if (g_ecx==1) {
        uint32_t value=setupsvc_half(g_esi+PC_PICKUP_FILTER_VALUE);
        fc_frame_cmp16(value,1);
        if (value==1) setupsvc_store(g_esi+PC_PICKUP_FILTER,8);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_esp=sp+4;
}

void fc_guest_teleport_init(void) {
    uint32_t sp=g_esp,f=sp-8;
    g_eax=MEM32(sp+12);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+8);
    SETUPSVC_INVOKE(f,0x41f313,FC_ENTRY(fc_guest_common_actor_method),FC_ACTOR_INIT_METHOD,g_esi,g_edi,g_eax);

    /* Read the definition after common setup. Double the authored Z and X
       and pass the new destination vector to the first height query. */
    g_edi=setupsvc_word(g_edi+PC_TELEPORT_DEFINITION);
    setupsvc_store(g_esi+PC_TELEPORT_DEST_Z,2*setupsvc_word(g_edi+PC_TELEPORT_DEF_DEST_Z));
    g_edx=2*setupsvc_word(g_edi+PC_TELEPORT_DEF_DEST_X);
    g_ecx=g_esi+PC_TELEPORT_DEST_X;
    setupsvc_store(g_esi+PC_TELEPORT_DEST_Y,0);
    setupsvc_store(g_ecx,g_edx);
    /* The destination selector is signed. */
    setup_layer(setupsvc_i8(g_edi+PC_TELEPORT_DEF_DEST_LAYER));
    SETUPSVC_INVOKE(f,0x41f35e,FC_ENTRY(fc_guest_floorshift),g_ecx,g_eax);
    g_ecx=g_eax+(setupsvc_i16(g_edi+PC_TELEPORT_DEF_DEST_HEIGHT)<<4);
    setupsvc_store(g_esi+PC_TELEPORT_DEST_Y,g_ecx);

    /* The entrance uses an unsigned selector and the actor's current position.
       Its adjusted height also sets the centre of the contact volume. */
    setup_layer(setupsvc_byte(g_edi+PC_TELEPORT_DEF_ENTRANCE_LAYER));
    g_edx=g_esi+PC_ACTOR_X;
    SETUPSVC_INVOKE(f,0x41f397,FC_ENTRY(fc_guest_floorshift),g_edx,g_eax);
    g_ecx=setupsvc_i16(g_edi+PC_TELEPORT_DEF_ENTRANCE_HEIGHT)<<4;
    g_eax+=g_ecx;
    setupsvc_store(g_esi+PC_ACTOR_CENTER_Y,g_eax);
    setupsvc_store(g_esi+PC_ACTOR_Y,g_eax);
    uint32_t extent=setupsvc_half(g_edi+PC_TELEPORT_DEF_EXTENT);
    setupsvc_store16(g_esi+PC_ACTOR_HEIGHT,extent);
    setupsvc_store16(g_esi+PC_ACTOR_RADIUS,extent);
    g_edx=setupsvc_i16(g_edi+PC_TELEPORT_DEF_EXTENT)<<4;
    setupsvc_store(g_esi+PC_ACTOR_VOLUME_RADIUS,g_edx);

    setupsvc_store8(g_esi+PC_TELEPORT_FILTER,setupsvc_byte(g_edi+PC_TELEPORT_DEF_FILTER));
    uint32_t flags=setupsvc_word(g_esi+PC_ACTOR_FLAGS);
    g_ecx=fc_frame_low16(g_ecx,setupsvc_half(g_edi+PC_TELEPORT_DEF_FILTER_VALUE));
    setupsvc_store16(g_esi+PC_TELEPORT_FILTER_VALUE,g_ecx);
    if (flags&0x80000) {
        uint32_t draw_flags=g_esi+PC_ACTOR_MODEL+PC_SHAPE_DRAW_FLAGS;
        setupsvc_store8(draw_flags,setupsvc_byte(draw_flags)&~16u);
    }
    g_edx=fc_frame_low8(g_edx,setupsvc_byte(g_edi+PC_TELEPORT_DEF_BYTE48));
    setupsvc_store(g_esi+PC_ACTOR_FLAGS,flags|0xa00011);
    uint32_t filter=setupsvc_byte(g_esi+PC_TELEPORT_FILTER);
    setupsvc_store8(g_esi+PC_TELEPORT_BYTE172,g_edx);
    /* A player-class filter also accepts contact with the player's proxy. */
    if (filter==FC_USE_CLASS && setupsvc_half(g_esi+PC_TELEPORT_FILTER_VALUE)==FC_CLASS_PLAYER)
        setupsvc_store8(g_esi+PC_TELEPORT_FILTER,FC_USE_PROXY_AS_PLAYER);
    setup_zero();
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_esp=sp+4;
}

static void setup_link_basis(uint32_t f) {
    uint32_t sp=f+40;
    g_edi=g_esi+PC_ACTOR_X;
    SETUPSVC_INVOKE(f,0x41d01e,FC_ENTRY(fc_guest_floorshift),g_edi,g_eax);
    g_edx=g_ebp+g_eax;
    setup_test8(g_ebx,1);
    setupsvc_store(g_esi+PC_ACTOR_Y,g_edx);
    if (g_ebx&1) {
        /* Sample again at the adjusted height. The normal can now
           belong to a different face than the first support. */
        g_eax=sp-12;
        SETUPSVC_INVOKE(f,0x41d03c,FC_ENTRY(fc_guest_floorquery),g_edi,g_eax,0,0);
        player_add(g_eax,g_ebp);
        setupsvc_store(g_esi+PC_ACTOR_Y,g_eax+g_ebp);
        g_ecx=sp+4;
        g_eax=MEM32(sp+12);
        g_edx=sp+8;
        SETUPSVC_INVOKE(f,0x41d058,FC_ENTRY(fc_guest_sincos),g_eax,g_edx,g_ecx);
        g_ebx=g_esi+PC_ACTOR_BASIS;
        g_eax=sp-24;
        g_ecx=sp-12;
        g_edx=MEM32(sp+8);
        MEM32(g_eax)=MEM32(sp+4);
        MEM32(g_eax+4)=0;
        MEM32(g_eax+8)=g_edx;
        SETUPSVC_INVOKE(f,0x41d086,FC_ENTRY(fc_guest_up_heading),g_ecx,g_eax,g_ebx);
    } else {
        g_ecx=MEM32(sp+12);
        g_edx=sp+12;
        g_eax=sp+4;
        SETUPSVC_INVOKE(f,0x41d0a1,FC_ENTRY(fc_guest_sincos),g_ecx,g_eax,g_edx);
        g_ebx=g_esi+PC_ACTOR_BASIS;
        uint32_t cosine=MEM32(sp+12);
        setupsvc_store(g_ebx+32,cosine);
        setupsvc_store(g_ebx,cosine);
        uint32_t sine=MEM32(sp+4);
        setupsvc_store(g_ebx+24,sine);
        setupsvc_store(g_ebx+16,65536);
        g_eax=0u-sine;
        setupsvc_store(g_ebx+8,g_eax);
        for (unsigned i=0;i<4;i++) setupsvc_store(g_ebx+28-8*i,0);
    }
    g_edi=0;
}

void fc_guest_linkinit(void) {
    uint32_t sp=g_esp,f=sp-40;
    g_eax=MEM32(sp+8);
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_ebp;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_edi=setupsvc_word(g_eax+8);
    /* Class 24 really edits the shared template before common setup. */
    if (setupsvc_byte(g_edi+PC_COMPONENT_DEF_CLASS)==24)
        setupsvc_store8(g_edi+PC_COMPONENT_DEF_CLASS,FC_CLASS_LINKED_MODEL);
    uint32_t kind=setupsvc_byte(g_edi+PC_COMPONENT_DEF_CLASS);
    bool compound=fc_component_builds_link(kind);
    /* A match leaves equal flags. The final class tested is 36. */
    fc_frame_cmp8(kind,compound ? kind : FC_CLASS_CAPTURE);
    g_ecx=MEM32(sp+12);
    g_esi=MEM32(sp+4);
    SETUPSVC_INVOKE(f,compound?0x41cfd2:0x41cfa7,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_eax,g_ecx);
    if (compound) {
        g_edx=(setupsvc_word(g_esi+PC_ACTOR_FLAGS)&0xffefdef7)|17;
        setupsvc_store(g_esi+PC_ACTOR_FLAGS,g_edx);
        g_ebp=setupsvc_i16(g_edi+PC_COMPONENT_DEF_HEIGHT)<<4;
        g_ecx=setupsvc_i16(g_edi+PC_COMPONENT_DEF_LINK_YAW);
        g_eax=setupsvc_i8(g_edi+PC_COMPONENT_DEF_LAYER);
        MEM32(sp+12)=g_ecx;
        g_ebx=setupsvc_byte(g_edi+PC_COMPONENT_DEF_LINK_FLAGS);
    } else {
        g_edx=setupsvc_i16(g_edi+PC_LINKED_DEF_YAW);
        g_eax=setupsvc_i8(g_edi+PC_LINKED_DEF_LAYER);
        g_ebp=setupsvc_word(g_edi+PC_LINKED_DEF_HEIGHT);
        MEM32(sp+12)=g_edx;
        g_ebx=setupsvc_byte(g_edi+PC_LINKED_DEF_FLAGS);
    }
    setup_layer(g_eax);
    setup_link_basis(f);
    g_edx=setupsvc_word(g_esi+PC_ACTOR_MODEL);
    g_eax=setupsvc_word(g_edx+PC_COMPONENT_MODEL_ANIM);
    player_sub(g_eax,0);
    if (g_eax) {
        g_ecx=g_esi+PC_LINKED_ANIMATION;
        SETUPSVC_INVOKE(f,0x41d0eb,FC_ENTRY(fc_guest_clip_initialize),g_eax,g_ecx,1,0);
    }
    uint32_t frame=setupsvc_i16(g_esi+PC_COMPONENT_FRAME);
    g_ecx=setupsvc_word(g_esi+PC_ACTOR_MODEL);
    g_edx=setupsvc_word(g_ecx+PC_MODEL_CONTACT_BOXES);
    player_shift(frame<<PC_BOX_POSE_SHIFT,(frame>>(32-PC_BOX_POSE_SHIFT))&1);
    g_eax=pc_contact_boxes(g_edx,frame);
    SETUPSVC_INVOKE(f,0x41d10a,FC_ENTRY(fc_guest_model_point),g_ebx,g_eax,g_esi+PC_ACTOR_BOUND_CENTER);
    setupsvc_store(g_esi+PC_LINKED_PARENT,0);
    g_eax=0;
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    player_add(sp-24,24);
    g_esp=sp+4;
}

/* The lift has three authored stop slots. Convert each signed height,
   dwell and rate with its own units, even if a stop starts inactive. */
static void setup_lift_stops(void) {
    uint32_t profile=g_edi,actor=g_esi;
    setupsvc_store8(actor+200,setupsvc_byte(profile+36));
    for (unsigned i=0;i<3;i++) {
        setupsvc_store(actor+160+4*i,setupsvc_i16(profile+38+2*i)<<4);
    }
    for (unsigned i=0;i<3;i++) {
        int32_t dwell=(int32_t)setupsvc_i16(profile+44+2*i);
        setupsvc_store(actor+172+4*i,dwell*256/218);
    }
    int32_t up=(int32_t)setupsvc_i16(profile+50);
    setupsvc_store(actor+184,up*16/300);
    int32_t down=(int32_t)setupsvc_i16(profile+52);
    g_edx=(uint32_t)(down*16/300);
    g_ecx=1;
    setupsvc_store8(actor+203,1);
    setupsvc_store(actor+188,g_edx);
    setupsvc_store8(actor+198,setupsvc_byte(profile+56));
    setupsvc_store8(actor+199,setupsvc_byte(profile+57));
    setupsvc_store8(actor+205,setupsvc_byte(profile+58));
    uint32_t first=setupsvc_byte(profile+37);
    setupsvc_store8(actor+201,first-1);
    setupsvc_store8(actor+202,first);
    uint32_t old=setupsvc_byte(actor+33);
    uint32_t next=setupsvc_byte(actor+202);
    g_edx=fc_frame_low8(g_edx,next);
    setupsvc_store8(actor+204,old);
    uint32_t count=setupsvc_byte(actor+200);
    setupsvc_store8(actor+33,0);
    if ((int8_t)next>=(int8_t)count) {
        uint32_t stop=setupsvc_byte(actor+201);
        setupsvc_store8(actor+203,2);
        setupsvc_store8(actor+202,stop-1);
    }
    uint32_t flags=setupsvc_byte(actor+198);
    setup_test8(flags,5);
    if (flags&5) setupsvc_store(actor+192,1);
    else {
        g_ecx=setupsvc_i8(actor+201);
        g_edx=setupsvc_word(actor+172+4*g_ecx);
        setupsvc_store(actor+192,g_edx);
    }
    setupsvc_store16(actor+196,0);
}

void fc_guest_deviceinit(void) {
    uint32_t sp=g_esp,f=sp-12;
    g_eax=MEM32(sp+12);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+8);
    SETUPSVC_INVOKE(f,0x4302f4,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_edi,g_eax);
    g_edi=setupsvc_word(g_edi+8);
    g_ebp=g_esi+160;
    setup_lift_stops();
    g_eax=setupsvc_byte(g_edi+57);
    SETUPSVC_INVOKE(f,0x43046c,FC_ENTRY(fc_guest_platformregister),g_esi,g_eax);
    g_ecx=setupsvc_i16(g_edi+54);
    g_eax=g_esi+44;
    MEM32(sp+12)=g_eax;
    SETUPSVC_INVOKE(f,0x430485,FC_ENTRY(fc_guest_worldbasis),g_ecx,0,0,g_eax);
    g_edx=g_esi+80;
    SETUPSVC_INVOKE(f,0x430497,FC_ENTRY(fc_guest_floorquery),g_edx,0,0,0);
    int count=(int8_t)setupsvc_byte(g_esi+200);
    for (int i=0;i<count;i++) {
        uint32_t stop=g_ebp+4*i;
        uint32_t absolute=setupsvc_word(stop)+g_eax;
        setupsvc_store(stop,absolute);
        g_edi=setupsvc_i8(g_esi+200);
        count=(int32_t)g_edi;
    }
    uint32_t index=setupsvc_i8(g_esi+201);
    uint32_t height=setupsvc_word(g_esi+160+4*index);
    uint32_t frame=setupsvc_i16(g_esi+112);
    setupsvc_store(g_esi+84,height);
    uint32_t model=setupsvc_word(g_esi+40);
    g_edx=setupsvc_word(model+52);
    g_ecx=MEM32(sp+12);
    g_eax=(frame<<4)+g_edx+8;
    player_shift(frame<<4,(frame>>28)&1);
    SETUPSVC_INVOKE(f,0x4304ef,FC_ENTRY(fc_guest_model_point),g_ecx,g_eax,g_esi+92);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_esp=sp+4;
}

/* The first aim record initializes the aircraft. The other two feed
   fire controllers in the separately allocated Sky Captain state. */
enum {
    PC_LEAD_FIRST_FLAGS=PC_AIRCRAFT_DEF_AIM+PC_AIM_FLAGS,
    PC_LEAD_OTHER=84, PC_LEAD_SECOND_AIM=88, PC_LEAD_THIRD_AIM=104,
    PC_LEAD_SECOND_FLAGS=PC_LEAD_SECOND_AIM+PC_AIM_FLAGS
};

static uint32_t setup_captain_state(void) {
    return setupsvc_word(g_esi+PC_ACTOR_CAPTAIN_STATE);
}

static void setup_captain_loadout(uint32_t f) {
    g_eax=setupsvc_word(PC_SESSION);
    setupsvc_store(g_eax+PC_SESSION_EVENT,0);
    g_eax=setupsvc_word(PC_SESSION);
    if ((int32_t)setupsvc_word(g_eax+PC_SESSION_LEVEL)<0) {
        setupsvc_store(g_eax+PC_SESSION_LEVEL,0);
        g_eax=setupsvc_word(PC_SESSION);
    }
    if ((int32_t)setupsvc_word(g_eax+PC_SESSION_LEVEL)>FC_CAPTAIN_LAST_LEVEL)
        setupsvc_store(g_eax+PC_SESSION_LEVEL,FC_CAPTAIN_LAST_LEVEL);
    g_ecx=MEM32(f+28);
    g_edi=setupsvc_word(g_ecx+8);
    uint16_t flags=fc_captain_base_flags(setupsvc_half(g_edi+PC_LEAD_FIRST_FLAGS));
    setupsvc_store16(g_edi+PC_LEAD_FIRST_FLAGS,flags);
    g_edx=setupsvc_word(PC_SESSION);
    int32_t level=(int32_t)setupsvc_word(g_edx+PC_SESSION_LEVEL);
    flags|=fc_captain_difficulty(level).first_bits;
    setup_test8(flags,flags);
    g_esi=MEM32(f+24);
    setupsvc_store16(g_edi+PC_LEAD_FIRST_FLAGS,flags);
    g_eax=MEM32(f+32);
    uint32_t profile=g_ecx;
    g_ecx=MEM32(f+20);
    SETUPSVC_INVOKE(f,0x42125e,FC_ENTRY(fc_guest_flightinit),g_ecx,g_esi,profile,g_eax);
    SETUPSVC_INVOKE(f,0x42126d,FC_ENTRY(fc_guest_poolalloc),PC_CAPTAIN_BYTES,2);
    setupsvc_store(g_esi+PC_ACTOR_CAPTAIN_STATE,g_eax);

    /* The child calls separate the two equipment decisions. */
    flags=fc_captain_base_flags(setupsvc_half(g_edi+PC_LEAD_SECOND_FLAGS));
    setupsvc_store16(g_edi+PC_LEAD_SECOND_FLAGS,flags);
    g_edx=setupsvc_word(PC_SESSION);
    level=(int32_t)setupsvc_word(g_edx+PC_SESSION_LEVEL);
    uint16_t second=fc_captain_difficulty(level).second_bits;
    if (second) setupsvc_store16(g_edi+PC_LEAD_SECOND_FLAGS,flags|second);
    g_eax=setup_captain_state();
    g_ecx=g_edi+PC_LEAD_SECOND_AIM;
    player_add(g_eax,PC_CAPTAIN_FIRST_WEAPON);
    g_eax+=PC_CAPTAIN_FIRST_WEAPON;
    SETUPSVC_INVOKE(f,0x4212b5,FC_ENTRY(fc_guest_cadenceinit),g_ecx,g_eax);
    g_edx=setup_captain_state();
    player_add(g_edx,PC_CAPTAIN_SECOND_WEAPON);
    g_edx+=PC_CAPTAIN_SECOND_WEAPON;
    g_eax=g_edi+PC_LEAD_THIRD_AIM;
    SETUPSVC_INVOKE(f,0x4212cb,FC_ENTRY(fc_guest_cadenceinit),g_eax,g_edx);
}

static void setup_captain_motion(void) {
    uint32_t settings=setupsvc_word(PC_SESSION);
    int32_t level=(int32_t)setupsvc_word(settings+PC_SESSION_LEVEL);
    uint32_t delta=fc_captain_difficulty(level).speed_delta;
    setupsvc_store(g_esi+PC_AIRCRAFT_SPEED,setupsvc_word(g_esi+PC_AIRCRAFT_SPEED)+delta);
    g_eax=setup_captain_state();
    g_ecx=setupsvc_word(g_esi+PC_AIRCRAFT_SPEED);
    setupsvc_store(g_eax+PC_CAPTAIN_SAVED_SPEED,g_ecx);
    g_edx=setup_captain_state();
    g_eax=fc_frame_low16(g_eax,setupsvc_half(g_esi+PC_AIRCRAFT_STEERING));
    setupsvc_store16(g_edx+PC_CAPTAIN_SAVED_STEERING,g_eax);
}

static void setup_captain_store_health(uint16_t value) {
    setupsvc_store16(g_esi+PC_ACTOR_MAX_HEALTH,value);
    setupsvc_store16(g_esi+PC_ACTOR_HEALTH,value);
}

/* Preserve the full multiply operands and flags for the first random
   draw. Only the rule's low halfword goes to the actor. Two separate
   level reads guard the stores, so levels 6 and 7 retain both values. */
static void setup_captain_health(void) {
    g_edx=setupsvc_word(PC_SESSION);
    g_ecx=setupsvc_word(g_edx+PC_SESSION_LEVEL);
    enum FcCaptainScale scale=fc_captain_difficulty((int32_t)g_ecx).health;
    if (scale==FC_CAPTAIN_REDUCE) {
        g_eax=fc_frame_low16(g_eax,setupsvc_half(g_esi+PC_ACTOR_MAX_HEALTH));
        FcCaptainHealth h=fc_captain_health(scale,g_ecx,(int16_t)g_eax);
        g_ebx=h.steps;
        uint32_t reduction=fc_frame_low16(g_edx,h.portion)*g_ebx;
        player_sub(g_eax,reduction);
        g_eax-=reduction;
        setup_captain_store_health(h.value);
        g_edx=setupsvc_word(PC_SESSION);
    }
    uint32_t high=setupsvc_word(g_edx+PC_SESSION_LEVEL);
    player_sub(high,7);
    scale=fc_captain_difficulty((int32_t)high).health;
    if (scale==FC_CAPTAIN_RAISE) {
        g_eax=fc_frame_low16(g_eax,setupsvc_half(g_esi+PC_ACTOR_MAX_HEALTH));
        uint16_t level=setupsvc_half(g_edx+PC_SESSION_LEVEL);
        FcCaptainHealth h=fc_captain_health(scale,level,(int16_t)g_eax);
        g_ecx=fc_frame_low16(g_ecx,h.steps);
        g_edx=fc_frame_low16(g_edx,h.portion);
        g_ecx*=g_edx;
        player_add(g_eax,g_ecx);
        g_eax+=g_ecx;
        setup_captain_store_health(h.value);
    }
}

static void setup_captain_defaults(uint32_t f) {
    setupsvc_call(0x42138d,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_ecx=fc_frame_low16(g_ecx,setupsvc_half(g_esi+PC_ACTOR_MAX_HEALTH));
    g_edx=setup_captain_state();
    g_eax&=63;
    g_ebx=4;
    g_ecx=fc_frame_low16(g_ecx,(int16_t)g_ecx>>1);
    player_sub(g_ecx,g_eax);
    g_ecx-=g_eax;
    setupsvc_store16(g_edx+PC_CAPTAIN_THRESHOLD,g_ecx);
    g_eax=setup_captain_state();
    setupsvc_store8(g_eax+PC_CAPTAIN_OTHER,setupsvc_byte(g_edi+PC_LEAD_OTHER));
    g_edx=setup_captain_state();
    setupsvc_store8(g_edx+PC_CAPTAIN_SAVED_MOVEMENT,setupsvc_byte(g_esi+PC_AIRCRAFT_MOVEMENT));
    setupsvc_store8(setup_captain_state()+PC_CAPTAIN_MODE,FC_SKY_DEFEND);
    setupsvc_store(setupsvc_word(PC_SESSION)+PC_SESSION_CPU_MODE,FC_SKY_DEFEND);
    setupsvc_store16(setup_captain_state()+PC_CAPTAIN_COUNTDOWN,0);
    /* All three fire controllers start with the same team filter.
       Read each value back before passing it on to the next weapon. */
    g_ecx=setup_captain_state();
    setupsvc_store8(g_ecx+PC_CAPTAIN_SECOND_WEAPON+PC_CADENCE_FIELD,4);
    g_edx=setup_captain_state();
    setupsvc_store8(g_edx+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_FIELD,4);
    g_eax=setup_captain_state();
    setupsvc_store8(g_esi+PC_AIRCRAFT_CADENCE+PC_CADENCE_FIELD,4);
    g_ecx=fc_frame_low16(g_ecx,setupsvc_byte(g_eax+PC_CAPTAIN_OTHER));
    setupsvc_store16(g_eax+PC_CAPTAIN_SECOND_WEAPON+PC_CADENCE_VALUE,g_ecx);
    g_eax=setup_captain_state();
    g_edx=fc_frame_low16(g_edx,setupsvc_half(g_eax+PC_CAPTAIN_SECOND_WEAPON+PC_CADENCE_VALUE));
    setupsvc_store16(g_eax+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_VALUE,g_edx);
    g_eax=setup_captain_state();
    g_ecx=fc_frame_low16(g_ecx,setupsvc_half(g_eax+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_VALUE));
    setupsvc_store16(g_esi+PC_AIRCRAFT_CADENCE+PC_CADENCE_VALUE,g_ecx);
    setupsvc_call(0x421438,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_edx=setup_captain_state();
    setupsvc_store8(g_edx+PC_CAPTAIN_POLICY,g_eax&1);
}

static void setup_captain_forces(uint32_t f) {
    for (unsigned i=PC_SESSION_OUTPOSTS;i<PC_SESSION_EVENT;i+=4) {
        uint32_t session=setupsvc_word(PC_SESSION);
        if (i<PC_SESSION_HOME_QUEUE) g_ecx=session;
        else g_edx=session;
        setupsvc_store(session+i,0);
    }
    g_eax=setupsvc_word(PC_SESSION);
    uint32_t level=setupsvc_word(g_eax+PC_SESSION_LEVEL);
    player_sub(level,0);
    uint32_t draw=0,settings=g_eax;
    if ((int32_t)level>0) {
        setupsvc_call(0x421480,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        draw=g_eax;
        settings=setupsvc_word(PC_SESSION);
        level=setupsvc_word(settings+PC_SESSION_LEVEL);
    }
    FcHomeForces forces=fc_initial_home_forces(level,draw);
    setupsvc_store(settings+PC_SESSION_HOME_QUEUE,forces.ground);
    setupsvc_store(setupsvc_word(PC_SESSION)+PC_SESSION_CPU_GROUND,forces.ground);
    if (forces.write_air) {
        setupsvc_store(setupsvc_word(PC_SESSION)+PC_SESSION_HOME_QUEUE+4,forces.air);
        setupsvc_store(setupsvc_word(PC_SESSION)+PC_SESSION_CPU_AIR,forces.air);
    }
    setupsvc_store(setupsvc_word(PC_SESSION)+PC_SESSION_CPU_POINTS,0);
}

static void setup_captain_goal(uint32_t f) {
    uint32_t home=setup_captain_state()+PC_CAPTAIN_HOME;
    for (unsigned offset=0;offset<12;offset+=4) {
        setupsvc_store(home+offset,setupsvc_word(g_esi+PC_ACTOR_X+offset));
    }
    g_eax=setupsvc_word(PC_PLAYER_ACTORS);
    g_ecx=setup_captain_state();
    player_add(g_eax,PC_ACTOR_X);
    g_eax+=PC_ACTOR_X;
    g_edx=setupsvc_word(g_eax);
    setupsvc_store(g_ecx+PC_CAPTAIN_PLAYER_START,g_edx);
    g_edx=setupsvc_word(g_eax+4);
    setupsvc_store(g_ecx+PC_CAPTAIN_PLAYER_START+4,g_edx);
    g_eax=setupsvc_word(g_eax+8);
    setupsvc_store(g_ecx+PC_CAPTAIN_PLAYER_START+8,g_eax);
    /* Copy the goal before clearing reservations or publishing the actor. */
    SETUPSVC_INVOKE(f,0x421536,FC_ENTRY(fc_guest_set_sky_captain_goal),g_esi);
    for (unsigned i=PC_ORDER_CPU_COUNTERS;i<72;i+=2)
        setupsvc_store16(setup_captain_state()+i,0);
    g_edx=setup_captain_state();
    setupsvc_store(g_edx+72,0);
    g_eax=setup_captain_state();
    setupsvc_store(g_eax+PC_CAPTAIN_CLAIM_CLOCK,0);
    setupsvc_store(PC_CAPTAIN_ACTOR,g_esi);
    g_ecx=setup_captain_state();
    player_add(g_ecx,PC_CAPTAIN_METER);
    g_ecx+=PC_CAPTAIN_METER;
    SETUPSVC_INVOKE(f,0x42157b,FC_ENTRY(fc_guest_meterreset),g_ecx);
    g_edx=setupsvc_i16(g_esi+PC_ACTOR_MAX_HEALTH);
    g_eax=setupsvc_i16(g_esi+PC_ACTOR_HEALTH);
    g_ecx=setup_captain_state();
    player_add(g_ecx,PC_CAPTAIN_METER);
    g_ecx+=PC_CAPTAIN_METER;
    SETUPSVC_INVOKE(f,0x42159a,FC_ENTRY(fc_guest_meterset),g_ecx,g_eax,g_edx);
}

void fc_guest_sky_captain_init(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    g_ebp=0;
    MEM32(sp-12)=g_esi;
    MEM32(f)=g_edi;
    setup_captain_loadout(f);
    setup_captain_motion();
    setup_captain_health();
    setup_captain_defaults(f);
    setup_captain_forces(f);
    setup_captain_goal(f);
    setup_zero();
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    g_esp=sp+4;
}

static void setup_end_player(uint32_t f) {
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    g_esp=f+20;
}

static void setup_camera_request(uint32_t state,uint32_t mode) {
#ifdef FC_DESKTOP_PLAYER
    /* Only suppress the requested view. The inbox still consumes the
       command, including when a later message shifts into its slot. */
    if (fc_camera_custom_controls() &&
        !fc_camera_for_player(MEM8(state+PC_PLAYER_INDEX)).allow_mission) return;
#endif
    setupsvc_store8(state+164,mode);
    setupsvc_store8(state+167,1);
    setupsvc_store8(state+166,1);
    setupsvc_store16(state+170,0);
    setupsvc_store16(state+174,900);
}

/* Consumed commands are removed in place. Revisit the shifted command
   at the same slot. Unhandled commands stay queued and move us forward. */
static void setup_player_commands(uint32_t f,unsigned step) {
    for (;;) {
        if (!step) {
            g_ecx-=95;
            g_eax=setupsvc_byte(g_edi+1);
            player_sub(g_ecx,3);
            step=5;
            if (g_ecx<4) {
                FC_SWITCH(0x447488+4*g_ecx);
                step=g_ecx+1;
            }
        }
        uint32_t site=0;
        switch (step) {
        case 1:
            setupsvc_store(g_esi+108,g_edx);
            site=0x4473f1;
            break;
        case 2: {
            g_ecx=setupsvc_word(g_ebx+172);
            g_eax<<=7;
            uint32_t old=setupsvc_half(g_ecx+208);
            uint32_t increment=(uint16_t)g_eax;
            player_flags(FK_NARROW(FK_ADD,16),old<<16,increment<<16,old+increment>65535);
            setupsvc_store16(g_ecx+208,old+increment);
            site=0x44740f;
            break;
        }
        case 3:
            setup_camera_request(g_esi,g_eax);
            site=0x447441;
            break;
        case 4:
            g_ecx=fc_frame_low8(g_ecx,setupsvc_byte(g_esi+192));
            setup_test8(g_ecx,g_ecx);
            if (!(uint8_t)g_ecx) setupsvc_store8(g_esi+765,g_eax);
            site=0x44745f;
            break;
        case 5:
            g_ebp++;
            g_edi+=2;
            break;
        }
        if (site) {
            SETUPSVC_INVOKE(f,site,FC_ENTRY(fc_guest_remove_pair),g_ebx,g_ebp);
            g_edx=0;
        }
        player_sub(g_ebp,4);
        if ((int32_t)g_ebp>=4) break;
        g_ecx=setupsvc_byte(g_edi);
        player_sub(g_ecx,g_edx);
        if (g_ecx==g_edx) break;
        step=0;
    }
    setup_end_player(f);
}

void fc_guest_pilotreset(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(sp-8)=g_ebp;
    g_ecx=setupsvc_byte(g_ebx+12);
    g_eax=g_ebx+12;
    g_edx=g_ebp=0;
    MEM32(sp-12)=g_esi;
    g_esi=setupsvc_word(g_ebx+172);
    player_sub(g_ecx,g_edx);
    MEM32(f)=g_edi;
    if (g_ecx) {
        g_edi=g_eax;
        setup_player_commands(f,0);
    } else setup_end_player(f);
}

void fc_guest_resume_pilotreset_0(void) { setup_player_commands(g_esp,0); }
void fc_guest_resume_pilotreset_1(void) { setup_player_commands(g_esp,1); }
void fc_guest_resume_pilotreset_2(void) { setup_player_commands(g_esp,2); }
void fc_guest_resume_pilotreset_3(void) { setup_player_commands(g_esp,3); }
void fc_guest_resume_pilotreset_4(void) { setup_player_commands(g_esp,4); }
void fc_guest_resume_pilotreset_5(void) { setup_player_commands(g_esp,5); }
void fc_guest_resume_pilotreset_6(void) { setup_player_commands(g_esp,6); }

static void setup_player_publish(uint32_t f) {
    const uint32_t players=0x511fd0;
    g_edx=setupsvc_word(g_ebp+8);
    g_eax=setupsvc_i8(g_edx+39);
    if (g_eax!=UINT32_MAX) {
        uint32_t previous=setupsvc_word(players+4*g_eax);
        player_sub(previous,0);
        if (!previous) goto available;
    }
    g_ecx=setupsvc_word(players);
    g_eax=0;
    player_sub(g_ecx,0);
    if (g_ecx) {
        g_ecx=players;
        do {
            g_ecx+=4;
            g_edx=setupsvc_word(g_ecx);
            g_eax++;
            player_sub(g_edx,0);
        } while (g_edx);
    }
available:
    setupsvc_store(players+4*g_eax,g_esi);
    setupsvc_store8(g_edi+193,g_eax);
    setupsvc_store8(g_edi+223,0);
    g_eax=setupsvc_word(g_ebp+8);
    SETUPSVC_INVOKE(f,0x446a62,FC_ENTRY(fc_guest_playerinitialize),g_eax,g_esi);
}

static void setup_player_models(uint32_t f) {
    setupsvc_store(g_esi+196,0);
    uint32_t record=setupsvc_word(g_ebp+4);
    for (unsigned i=0;i<4;i++) {
        uint32_t slot=setupsvc_word(record+24+8*i);
        uint32_t model=slot?setupsvc_word(slot):0;
        setupsvc_store(g_esi+224+4*i,model);
        if (i==3) {
            g_eax=model;
            if (slot) player_sub(slot,0);
            else player_test(0);
        }
    }
    setupsvc_store16(g_edi+374,0);
    setupsvc_store16(g_edi+372,0);
    g_ecx=setupsvc_word(g_esi+228);
    g_edx=g_edi+376;
    SETUPSVC_INVOKE(f,0x446adc,FC_ENTRY(fc_guest_framepose),g_edx,g_ecx,0);
    g_eax=setupsvc_word(g_esi+228);
    g_ecx=g_edi+452;
    SETUPSVC_INVOKE(f,0x446af3,FC_ENTRY(fc_guest_framepose),g_ecx,g_eax,0);
    g_edx=setupsvc_word(g_esi+232);
    g_eax=g_edi+528;
    SETUPSVC_INVOKE(f,0x446b0a,FC_ENTRY(fc_guest_framepose),g_eax,g_edx,0);
    g_ecx=(setupsvc_word(g_esi+36)&0xfeffffae)|0x40800300;
    player_test(g_ecx);
    setupsvc_store(g_esi+36,g_ecx);
    SETUPSVC_INVOKE(f,0x446b25,FC_ENTRY(fc_guest_playerattach),g_esi);
    setupsvc_store(g_esi+220,g_eax);
    setupsvc_store(g_eax+36,setupsvc_word(g_eax+36)|16);
    g_ecx=8;
    setupsvc_store(g_esi+36,setupsvc_word(g_esi+36)|8);
    g_eax=setupsvc_word(g_esi+220);
    g_edx=setupsvc_word(g_eax+36)|8;
    setupsvc_store(g_eax+36,g_edx);
    setupsvc_store8(g_esi+182,0);
    setupsvc_store(g_esi+140,0);
}

static void setup_player_position(uint32_t f) {
    g_edx=setupsvc_word(g_ebp+8);
    setup_layer(setupsvc_i8(g_edx+38));
    g_ebp=g_esi+80;
    SETUPSVC_INVOKE(f,0x446b87,FC_ENTRY(fc_guest_floorshift),g_ebp,g_eax);
    setupsvc_store(g_esi+84,g_eax+512);
    for (unsigned i=0;i<12;i+=4) {
        g_ecx=setupsvc_word(g_ebp+i);
        setupsvc_store(g_edi+196+i,g_ecx);
    }
    g_edx=MEM32(f+24);
    g_eax=setupsvc_word(g_edx+8);
    g_ecx=fc_frame_low16(g_ecx,setupsvc_half(g_eax+36));
    setupsvc_store(g_edi+768,0);
    setupsvc_store16(g_edi+210,g_ecx);
    setupsvc_store16(g_edi+766,0);
    setupsvc_store8(g_edi+787,0);
    setupsvc_store8(g_edi+785,0);
}

/* Scale only after the co-op bonus. The default switch edge goes
   straight to division with the unscaled input. */
static void setup_player_meter(uint32_t f,unsigned option) {
    FcInitialHealth health=fc_initial_health(g_ecx,option);
    g_ecx=health.hundredths;
    if (health.protect) {
        g_edx=(uint32_t)(int8_t)g_eax;
        setupsvc_store8(PC_PLAYER_OVERRIDE+g_edx,1);
    }
    g_edx=(uint32_t)health.limit;
    g_eax=(uint32_t)(int16_t)health.limit;
    player_add(g_edi,PC_PLAYER_METERS);
    g_edi=pc_player_meter(g_edi,0);
    setupsvc_store16(g_esi+PC_ACTOR_HEALTH,g_edx);
    setupsvc_store16(g_esi+PC_ACTOR_MAX_HEALTH,g_edx);
    SETUPSVC_INVOKE(f,0x446c7f,FC_ENTRY(fc_guest_meterset),g_edi,g_eax,g_eax);
    SETUPSVC_INVOKE(f,0x446c88,FC_ENTRY(fc_guest_playerfinalize),g_esi);
    setup_end_player(f);
}

void fc_guest_pilotinit(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(f)=g_edi;
    SETUPSVC_INVOKE(f,0x44699b,FC_ENTRY(fc_guest_poolalloc),PC_PLAYER_BYTES,2);
    g_esi=MEM32(sp+4);
    g_edi=g_eax;
    setupsvc_store(g_esi+PC_ACTOR_PLAYER,g_edi);
    g_ebx=g_ecx=0;
    for (unsigned i=16;i;i--) setupsvc_store16(g_edi+2*(i-1),0);
    for (unsigned i=4;i;i--) setupsvc_store(g_edi+32+4*(i-1),0);
    player_flags(FK_DEC,1,1,0);
    g_eax=MEM32(sp+12);
    g_ebp=MEM32(sp+8);
    SETUPSVC_INVOKE(f,0x4469df,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_ebp,g_eax);
    g_edx=setupsvc_word(g_esi+40);
    g_ecx=g_esi+200;
    g_eax=setupsvc_word(g_edx+16);
    SETUPSVC_INVOKE(f,0x4469f8,FC_ENTRY(fc_guest_clip_initialize),g_eax,g_ecx,1,0);
    g_ecx=fc_frame_low8(g_ecx,(setupsvc_byte(g_esi+114)&0xef)|32);
    setupsvc_store8(g_esi+114,g_ecx);
    setupsvc_store(0x511f50,setupsvc_word(0x511f50)+1);
    setup_player_publish(f);
    setup_player_models(f);
    setup_player_position(f);
    g_ebp=setupsvc_word(0x511f80);
    g_ecx=setupsvc_i16(g_esi+PC_ACTOR_MAX_HEALTH);
    if (setupsvc_word(g_ebp+12)==2 && !setupsvc_word(g_ebp+92)) {
        g_eax=(uint32_t)fc_coop_health_bonus((int32_t)g_ecx);
        g_ecx+=g_eax;
    }
    uint32_t state=setupsvc_word(g_esi+PC_ACTOR_PLAYER);
    uint32_t player=setupsvc_byte(state+PC_PLAYER_INDEX);
    g_eax=fc_frame_low8(g_eax,player);
    g_edx=player?38:2;
    g_ebp=setupsvc_word(g_ebp+4*g_edx);
    if (g_ebp<=3) FC_SWITCH(0x446c98+4*g_ebp);
    setup_player_meter(f,g_ebp);
}

void fc_guest_resume_pilotinit_0(void) { setup_player_meter(g_esp,2); }
void fc_guest_resume_pilotinit_1(void) { setup_player_meter(g_esp,1); }
void fc_guest_resume_pilotinit_2(void) { setup_player_meter(g_esp,0); }
void fc_guest_resume_pilotinit_3(void) { setup_player_meter(g_esp,3); }
void fc_guest_resume_pilotinit_4(void) { setup_player_meter(g_esp,4); }
