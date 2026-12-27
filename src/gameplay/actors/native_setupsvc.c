#include "native_setupsvc.h"
#include "native_actorsvc.h"
#include "gameplay/combat/native_cadence.h"
#include "math/native_integer.h"

enum FcUseCondition fc_use_condition(uint8_t code) {
    if (code<FC_USE_CLASS || code>FC_USE_PROXY_AS_PLAYER) return FC_USE_REQUEST;
    return (enum FcUseCondition)code;
}

uint8_t fc_use_class_with_proxy(uint8_t actor_class) {
    return actor_class==FC_CLASS_PLAYER_PROXY?FC_CLASS_PLAYER:actor_class;
}

int fc_use_accepts_number(uint8_t actor_class) {
    return actor_class!=FC_CLASS_COMPOUND_PART;
}

uint32_t fc_use_team_mask(uint32_t target,uint8_t team) {
    /* Keep one bit in the full target. The usual signed comparison
       still follows, so a set team bit alone does not grant access. */
    return target & (1u<<(team&31));
}

int fc_use_proxy_shot(uint8_t actor_class,uint32_t actor,uint8_t (*source_class)(uint32_t)) {
    return actor_class==FC_CLASS_SHOT && source_class(actor)==FC_CLASS_PLAYER_PROXY;
}

int fc_use_players_ready(uint32_t actor,uint8_t actor_class,const FcUsePlayers *players) {
    /* Only a real player restricts the check to its own slots. A proxy
       can match as a player above and still has to check both slots. */
    for (unsigned slot=0;slot<2;slot++) {
        if (actor_class==FC_CLASS_PLAYER && players->occupant(slot)!=actor) continue;
        if (players->blocked(slot)) return 0;
    }
    return 1;
}

FcRigResponse fc_rig_response(int16_t health,uint8_t mode,uint8_t policy) {
    if (!fc_rig_can_react(health) || mode==FC_RIG_HOLD_TARGET_MODE)
        return (FcRigResponse){FC_RIG_KEEP,FC_RIG_NO_CHECK};
    /* Starting a retreat bypasses the ordinary target. Only a rig
       already retreating consults its separately saved attacker. */
    if (health<5 && !(policy&FC_RIG_NO_RETREAT))
        return (FcRigResponse){FC_RIG_RETREAT,mode==FC_RIG_RETREAT_MODE?FC_RIG_SAVED:FC_RIG_NO_CHECK};
    if (mode==0) return (FcRigResponse){FC_RIG_ENGAGE,FC_RIG_NO_CHECK};
    if (mode==1) return (FcRigResponse){FC_RIG_RETARGET,FC_RIG_CURRENT};
    return (FcRigResponse){FC_RIG_KEEP,FC_RIG_NO_CHECK};
}

FcRigPriority fc_rig_priority(enum FcRigSlot slot,int occupied,uint8_t attacker,uint8_t incumbent) {
    /* Only the retreat slot admits a new target when empty. A tie
       keeps the incumbent even when the upper damage bits differ. */
    attacker&=15;
    incumbent&=15;
    int accept=occupied?attacker>incumbent:slot==FC_RIG_SAVED;
    return (FcRigPriority){attacker,incumbent,accept};
}

/* The magnitude of INT32_MIN stays negative on the signed shift. Divide
   its resulting bit pattern as unsigned, then wrap the 300-tick product. */
FcPickupPeriod fc_pickup_period(uint32_t rate) {
    uint32_t divisor=fc_asr32(fc_magnitude32(rate),1);
    uint32_t scale=divisor?0x80000000u/divisor:0;
    uint32_t product=scale*300u;
    uint32_t ticks=fc_asr32((int32_t)rate>0?product:0u-product,16);
    return (FcPickupPeriod){scale,product,ticks,(int32_t)ticks<=0};
}

FcPickupStep fc_pickup_step(uint32_t accrued,uint32_t period) {
    int64_t elapsed=(int32_t)accrued;
    int32_t interval=(int32_t)period;
    if (elapsed<interval) return (FcPickupStep){0,accrued,0};
    /* A corrupt zero interval still reaches delivery in the preview. */
    if (!interval) return (FcPickupStep){0,accrued,1};
    return (FcPickupStep){(uint32_t)(elapsed/interval),(uint32_t)(elapsed%interval),1};
}

enum FcPickupRecipient fc_pickup_recipient(int collector,int32_t players,uint32_t mode) {
    if (collector) return FC_PICKUP_PERSONAL;
    if (fc_pickup_can_share(players) && !mode) return FC_PICKUP_SHARED_HEALTH;
    return FC_PICKUP_NONE;
}

FcPickupAmount fc_pickup_amount(int immediate,uint32_t amount,uint32_t periods) {
    /* Only immediate pickups use a negative amount for a full refill. */
    if (immediate) return (FcPickupAmount){amount,amount,(int32_t)amount<0};
    return (FcPickupAmount){2u*periods,periods,0};
}

FcPickupTimers fc_pickup_timers(uint32_t payload) {
    return (FcPickupTimers){payload&FC_PICKUP_BLINK?13500:0,
                            payload&FC_PICKUP_PROTECTION?6000:0};
}

static unsigned pickup_bank(uint32_t payload,enum FcAmmoBank bank,const FcPickupSupplies *ops) {
    unsigned mask=fc_award_slots(payload,bank),slot=0;
    for (;mask;mask>>=1,slot++)
        if (mask&1) ops->supply(ops->context,bank,slot,mask);
    return slot;
}

unsigned fc_pickup_supplies(uint32_t payload,const FcPickupSupplies *ops) {
    /* Each bank has a fourth bit that can reach adjacent storage. */
    pickup_bank(payload,FC_AMMO_PRIMARY,ops);
    return pickup_bank(ops->payload(ops->context),FC_AMMO_BOOST,ops);
}

enum FcSurfaceAction fc_video_surface_action(int seen,int frame,int same_stream) {
    if (seen && (!frame || !same_stream)) return FC_SURFACE_EXPIRE;
    return frame?FC_SURFACE_SHOW:FC_SURFACE_WAIT;
}

uint16_t fc_captain_base_flags(uint16_t flags) {
    return (flags&~7u)|FC_CADENCE_ALTERNATE;
}

FcCaptainDifficulty fc_captain_difficulty(int32_t level) {
    return (FcCaptainDifficulty){
        .first_bits=level<1?6:2,
        .second_bits=level<3?6:level<7?2:0,
        .speed_delta=((uint32_t)level-3u)*(level<3?2048u:1056u),
        .health=level<6?FC_CAPTAIN_REDUCE:level>7?FC_CAPTAIN_RAISE:FC_CAPTAIN_UNSCALED
    };
}

FcCaptainHealth fc_captain_health(enum FcCaptainScale scale,uint32_t level,int16_t maximum) {
    /* Round down the signed quarter or eighth before multiplying.
       Even a negative maximum and a wrapped sum retain those low bits. */
    uint32_t base=(uint32_t)maximum;
    if (scale==FC_CAPTAIN_REDUCE) {
        uint32_t steps=fc_asr32(7u-level,1),quarter=fc_asr32(base,2);
        return (FcCaptainHealth){steps,(int16_t)quarter,(uint16_t)(base-steps*quarter)};
    }
    if (scale==FC_CAPTAIN_RAISE) {
        uint32_t steps=(uint16_t)(level-7u),eighth=fc_asr32(base,3);
        return (FcCaptainHealth){steps,(int16_t)eighth,(uint16_t)(base+steps*eighth)};
    }
    return (FcCaptainHealth){0,0,(uint16_t)base};
}

/* Internal difficulty is zero-based. The first level skips the budget
   draw. On saturation the PC leaves the air count as it was, even
   though the queue was cleared. Preserve the skipped write explicitly. */
FcHomeForces fc_initial_home_forces(unsigned difficulty,uint32_t draw) {
    if (!difficulty) return (FcHomeForces){0,0,1};
    if (difficulty>FC_CAPTAIN_LAST_LEVEL) difficulty=FC_CAPTAIN_LAST_LEVEL;
    unsigned ground=FC_CAPTAIN_LAST_LEVEL-difficulty+(draw&3);
    if (ground>=10) return (FcHomeForces){10,0,0};
    return (FcHomeForces){ground,10-ground,1};
}
