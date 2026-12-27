/* Sky Captain scans the roster, picks a course and aim, then spends
   the team's points according to his final mode. Only the current
   decision owns these rankings. Orders enter the mission's queues. */
#include "math/native_math.h"
#include "math/native_rng.h"
#include "math/native_integer.h"
#include "sky_captain.h"
#include "gameplay/actors/actor_class.h"
#include "platform/records.h"
#include "native_flight.h"
#include "sky_captain_rules.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "rewrite_aircraft_layout.h"
#include "gameplay/player/rewrite_form_layout.h"

static void store(uint32_t at,unsigned width,uint32_t value) {
    if (width==1) fc_set_u8(at,(uint8_t)value);
    else if (width==2) fc_set_u16(at,(uint16_t)value);
    else fc_set_u32(at,value);
}

static uint32_t owner_of(uint32_t actor) { return fc_get_u32(actor+PC_ACTOR_CAPTAIN_STATE); }
static uint32_t mission(void) { return fc_get_u32(PC_SESSION); }
static unsigned team(uint32_t actor) { return fc_get_u8(actor+PC_ACTOR_TEAM); }
static unsigned mode(uint32_t actor) { return fc_get_u8(owner_of(actor)+PC_CAPTAIN_MODE); }
static uint32_t field(unsigned offset) { return fc_get_u32(mission()+offset); }
static int32_t amount(unsigned offset) { return fc_sky_signed(field(offset)); }
static int16_t signed_half(uint16_t value) {
    return (int16_t)(value>INT16_MAX?(int32_t)value-65536:value);
}
static uint32_t course(uint32_t actor) { return fc_get_u32(actor+PC_AIRCRAFT_TARGET); }
static uint32_t aim(uint32_t actor) {
    return fc_get_u32(actor+PC_AIRCRAFT_CADENCE+PC_CADENCE_TARGET);
}

/* Publish the slot before sampling its generation. An unchanged slot
   keeps its original generation even after a replacement actor appears. */
void fc_set_captain_course(uint32_t actor,uint32_t target) {
    if (!target) return;
    FcSkyTargets state={.movement.handle=course(actor)};
    if (fc_sky_move(&state,(FcSkyRef){.handle=target})) {
        store(actor+PC_AIRCRAFT_TARGET,4,target);
        store(actor+PC_AIRCRAFT_TARGET_ID,4,fc_get_u32(target+PC_ACTOR_ID));
    }
    store(actor+PC_AIRCRAFT_MOVEMENT,1,state.movement_state);
}

/* Three mirrored controllers. Reopen the owner and copy the previous
   lane's published value before proceeding. The records may alias. */
static void mirror_field(uint32_t actor,uint32_t owner,unsigned offset,unsigned width,uint32_t value) {
    unsigned second=PC_CAPTAIN_SECOND_WEAPON+offset;
    unsigned first=PC_CAPTAIN_FIRST_WEAPON+offset;
    store(owner+second,width,value);
    owner=owner_of(actor);
    value=width==2?fc_get_u16(owner+second):fc_get_u32(owner+second);
    store(owner+first,width,value);
    owner=owner_of(actor);
    value=width==2?fc_get_u16(owner+first):fc_get_u32(owner+first);
    store(actor+PC_AIRCRAFT_CADENCE+offset,width,value);
}

void fc_set_captain_aim(uint32_t actor,uint32_t target) {
    uint32_t cadence=actor+PC_AIRCRAFT_CADENCE;
    if (target) {
        FcSkyTargets state={.weapon.handle=aim(actor)};
        if (fc_sky_aim(&state,(FcSkyRef){.handle=target},0)!=FC_SKY_AIM) return;
        store(owner_of(actor)+PC_CAPTAIN_SECOND_WEAPON+PC_CADENCE_TARGET,4,target);
        store(owner_of(actor)+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_TARGET,4,target);
        uint32_t owner=owner_of(actor);
        store(cadence+PC_CADENCE_TARGET,4,target);
        mirror_field(actor,owner,PC_CADENCE_TARGET_ID,4,fc_get_u32(target+PC_ACTOR_ID));
        return;
    }
    /* Restore the delay even when the team selector is already active. */
    uint32_t owner=owner_of(actor);
    store(owner+PC_CAPTAIN_SECOND_WEAPON+PC_CADENCE_COUNTDOWN,2,fc_get_u16(cadence+PC_CADENCE_PERIOD));
    owner=owner_of(actor);
    store(owner+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_COUNTDOWN,2,
          fc_get_u16(owner+PC_CAPTAIN_SECOND_WEAPON+PC_CADENCE_COUNTDOWN));
    owner=owner_of(actor);
    uint32_t selector=fc_get_u8(cadence+PC_CADENCE_FIELD);
    store(cadence+PC_CADENCE_COUNTDOWN,2,fc_get_u16(owner+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_COUNTDOWN));
    if (selector==4) return;
    store(owner+PC_CAPTAIN_SECOND_WEAPON+PC_CADENCE_FIELD,1,4);
    store(owner_of(actor)+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_FIELD,1,4);
    owner=owner_of(actor);
    store(cadence+PC_CADENCE_FIELD,1,4);
    mirror_field(actor,owner,PC_CADENCE_VALUE,2,fc_get_u8(owner+PC_CAPTAIN_OTHER));
}

void fc_refresh_captain_goal(uint32_t actor) {
    uint32_t owner=owner_of(actor);
    uint8_t state=fc_get_u8(owner+PC_CAPTAIN_MODE);
    if (state>FC_SKY_DEFEND) return;
    uint32_t source=owner+(state==FC_SKY_DEFEND?PC_CAPTAIN_HOME:PC_CAPTAIN_PLAYER_START);
    for (unsigned i=0;i<12;i+=4) {
        uint32_t value;
        if (state==FC_SKY_PATROL) {
            uint32_t home=fc_get_u32(owner+PC_CAPTAIN_HOME+i);
            value=fc_sky_midpoint(home,fc_get_u32(source+i));
        } else value=fc_get_u32(source+i);
        store(actor+PC_AIRCRAFT_GOAL+i,4,value);
    }
    if (state==FC_SKY_ESCORT) store(mission()+PC_SESSION_EVENT,4,1);
}

typedef struct {
    uint32_t actor;
    FcSkyRank ranks[FC_SKY_CANDIDATES];
    uint32_t home_count,escort_weight,missed_posts;
    uint8_t previous_mode;
} CaptainDecision;

static FcSkyRank read_rank(const FcSkyRank *ranks,FcSkyChoice key) {
    return ranks[key];
}
static uint32_t candidate(const FcSkyRank *ranks,FcSkyChoice key) {
    return ranks[key].handle;
}
static bool record_best(CaptainDecision *d,FcSkyChoice key,uint32_t actor,int32_t score) {
    FcSkyRank *rank=&d->ranks[key];
    if (!fc_sky_improves(rank->handle,rank->score,score)) return false;
    *rank=(FcSkyRank){actor,score};
    return true;
}
static void change_mode(uint32_t actor,uint8_t next) {
    store(owner_of(actor)+PC_CAPTAIN_MODE,1,next);
    store(mission()+PC_SESSION_CPU_MODE,4,next);
}
static int32_t distance_from(uint32_t actor,uint32_t position) {
    uint32_t dx=fc_get_u32(actor+PC_ACTOR_X)-fc_get_u32(position);
    uint32_t dz=fc_get_u32(actor+PC_ACTOR_Z)-fc_get_u32(position+8);
    return fc_sky_planar(dx,dz);
}

static void inspect_actor(CaptainDecision *d,uint32_t actor) {
    if (!fc_get_u32(actor+PC_ACTOR_ID)) return;
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
    switch (kind) {
    case FC_CLASS_PLAYER: case FC_CLASS_ANIMATED: case 6: case FC_CLASS_TURRET:
    case FC_CLASS_AIRCRAFT: case FC_CLASS_SQUAD: case FC_CLASS_CAPTURE: break;
    default: return;
    }
    unsigned side=team(actor);
    uint32_t owner=owner_of(d->actor);
    unsigned other=fc_get_u8(owner+PC_CAPTAIN_OTHER);
    uint8_t damage=kind==FC_CLASS_AIRCRAFT?fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND):0;
    if (side!=other && !(kind==FC_CLASS_CAPTURE && side!=team(d->actor)) &&
        kind!=FC_CLASS_TURRET) {
        if (side==team(d->actor)) {
            int32_t distance=distance_from(actor,owner+PC_CAPTAIN_PLAYER_START);
            FcSkySight ally=fc_sky_friendly(kind,damage,distance);
            /* Every improvement contributes even if a later actor wins. */
            if (ally.slot!=FC_SKY_NO_TARGET && record_best(d,ally.slot,actor,distance))
                d->escort_weight+=ally.weight;
        }
        return;
    }
    if (kind==FC_CLASS_ANIMATED || kind==FC_CLASS_TURRET ||
        kind==FC_CLASS_AIRCRAFT || kind==FC_CLASS_SQUAD) {
        int32_t distance=distance_from(actor,owner+PC_CAPTAIN_HOME);
        FcSkySight home=fc_sky_home(kind,damage,distance,side==team(d->actor));
        if (home.slot!=FC_SKY_NO_TARGET) record_best(d,home.slot,actor,distance);
        d->home_count+=home.weight;
    }
    uint32_t dx=fc_get_u32(actor+PC_ACTOR_X)-fc_get_u32(d->actor+PC_ACTOR_X);
    uint32_t dz=fc_get_u32(actor+PC_ACTOR_Z)-fc_get_u32(d->actor+PC_ACTOR_Z);
    int32_t score=fc_sky_signed(fc_sky_opponent_score(dx,dz,field(PC_SESSION_LEVEL)));
    switch (kind) {
    case FC_CLASS_PLAYER: {
        FcSkyRank player=d->ranks[FC_SKY_PLAYER];
        if (player.handle && player.score<=score) break;
        uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
        if (signed_half(fc_get_u16(state+PC_PLAYER_BLINK))<=0 &&
            signed_half(fc_get_u16(state+PC_PLAYER_PROTECTION))<=0)
            record_best(d,FC_SKY_PLAYER,actor,score);
        break;
    }
    case FC_CLASS_ANIMATED: record_best(d,FC_SKY_OP_5,actor,score); break;
    case FC_CLASS_SQUAD: record_best(d,FC_SKY_OP_28,actor,score); break;
    case FC_CLASS_AIRCRAFT: record_best(d,fc_sky_heavy_opponent(damage),actor,score); break;
    case FC_CLASS_CAPTURE:
        if (side==other) record_best(d,FC_SKY_OP_36,actor,score);
        else if (side!=team(d->actor)) {
            /* The first neutral also spends a draw. Later challengers
               perturb the previous score before the comparison. */
            FcSkyRank *neutral=&d->ranks[FC_SKY_NEUTRAL_36];
            uint32_t draw=fc_random_primary();
            neutral->score=fc_sky_signed(fc_sky_capture_score((uint32_t)neutral->score,draw));
            record_best(d,FC_SKY_NEUTRAL_36,actor,score);
        }
        break;
    }
}

static void scan_targets(CaptainDecision *d) {
    for (uint32_t actor=fc_get_u32(PC_ACTOR_HEAD);actor;actor=fc_get_u32(actor+PC_ACTOR_NEXT))
        inspect_actor(d,actor);
    d->previous_mode=mode(d->actor);
    bool attacked=d->ranks[FC_SKY_HOME_28].handle || d->ranks[FC_SKY_HOME_5].handle;
    uint8_t next=fc_sky_after_scan(d->previous_mode,attacked,fc_sky_signed(d->home_count));
    if (next!=d->previous_mode) change_mode(d->actor,next);
}

/* Aim uses the full root except for heavy aircraft, which still take
   the distance measurement but compare their weighted priority score. */
static bool can_reach(uint32_t actor,FcSkyRank target,FcSkyChoice key) {
    uint32_t dx=fc_get_u32(target.handle+PC_ACTOR_X)-fc_get_u32(actor+PC_ACTOR_X);
    uint32_t dz=fc_get_u32(target.handle+PC_ACTOR_Z)-fc_get_u32(actor+PC_ACTOR_Z);
    uint32_t range=fc_root_q16(fc_sky_square(dx)+fc_sky_square(dz));
    uint32_t limit=(uint32_t)signed_half(fc_get_u16(actor+PC_AIRCRAFT_CADENCE+PC_CADENCE_RANGE))<<4;
    int32_t distance=key==FC_SKY_OP_9_HIGH?target.score:fc_sky_signed(range);
    return fc_sky_reachable(distance,fc_sky_signed(limit));
}

static void protect_home(CaptainDecision *d) {
    uint32_t actor=d->actor;
    if (mode(actor)!=FC_SKY_DEFEND) return;
    FcSkyChoice key=fc_sky_protect(d->ranks[FC_SKY_HOME_28],d->ranks[FC_SKY_HOME_5],
                                   fc_sky_signed(d->home_count));
    if (key==FC_SKY_NO_TARGET) {
        change_mode(actor,FC_SKY_PATROL);
        return;
    }
    if (key==FC_SKY_PLAYER) {
        uint32_t player=fc_get_u32(PC_PLAYER_ACTORS);
        if (course(actor)!=player) fc_set_captain_course(actor,player);
        return;
    }
    FcSkyRank target=d->ranks[key];
    if (aim(actor)!=target.handle && can_reach(actor,target,key)) fc_set_captain_aim(actor,target.handle);
    if (course(actor)!=target.handle) fc_set_captain_course(actor,target.handle);
}

static void escort(CaptainDecision *d) {
    uint32_t actor=d->actor;
    uint8_t before=mode(actor);
    if (before==FC_SKY_DEFEND) return;
    uint8_t next=fc_sky_after_threats(before,fc_sky_signed(d->escort_weight));
    if (before!=next) change_mode(actor,next);
    if (mode(actor)!=FC_SKY_ESCORT) return;
    FcSkyRank dreadnought=d->ranks[FC_SKY_FRIEND_28],tank=d->ranks[FC_SKY_FRIEND_5];
    FcSkyChoice follow=fc_sky_escort(dreadnought,tank);
    if (follow==FC_SKY_FRIEND_28) {
        uint32_t target=dreadnought.handle;
        if (course(actor)==target) return;
        FcSkyRank turret=d->ranks[FC_SKY_NEUTRAL_36];
        if (!aim(actor) && turret.handle && turret.score<0x10000) target=turret.handle;
        if (course(actor)!=target) fc_set_captain_course(actor,target);
    } else if (follow==FC_SKY_FRIEND_5) {
        if (course(actor)==tank.handle) return;
        fc_set_captain_aim(actor,0);
        fc_set_captain_course(actor,tank.handle);
    } else change_mode(actor,FC_SKY_PATROL);
}

/* Patrol can keep one course but aim at the player. A capturable
   turret is only a destination. Its range does not select a weapon. */
static void patrol_targets(CaptainDecision *d) {
    uint32_t actor=d->actor;
    if (mode(actor)!=FC_SKY_PATROL) return;
    FcSkyRank player=d->ranks[FC_SKY_PLAYER];
    bool wounded=false;
    if (player.handle && player.score<FC_SKY_PLAYER_SCORE_LIMIT) {
        int16_t maximum=signed_half(fc_get_u16(player.handle+PC_ACTOR_MAX_HEALTH));
        wounded=fc_sky_wounded(signed_half(fc_get_u16(player.handle+PC_ACTOR_HEALTH)),maximum);
    }
    FcSkyChoice key=fc_sky_pursuit(d->ranks,wounded).target;
    if (key==FC_SKY_NO_TARGET) {
        if (fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT)!=FC_FLIGHT_RETURNING) {
            store(actor+PC_AIRCRAFT_MOVEMENT,1,FC_FLIGHT_RETURNING);
            fc_refresh_captain_goal(actor);
        }
    } else {
        FcSkyRank target=d->ranks[key];
        if (key!=FC_SKY_NEUTRAL_36 && key!=FC_SKY_OP_36 &&
            aim(actor)!=target.handle && can_reach(actor,target,key))
            fc_set_captain_aim(actor,target.handle);
        if (course(actor)!=target.handle) {
            fc_set_captain_course(actor,target.handle);
            if (key==FC_SKY_PLAYER) store(mission()+PC_SESSION_EVENT,4,3);
        }
    }
    if (player.handle && !fc_sky_keep_aim(aim(actor),player.handle,d->ranks,candidate) &&
        can_reach(actor,player,FC_SKY_PLAYER_OVERRIDE)) {
        fc_set_captain_aim(actor,player.handle);
        store(mission()+PC_SESSION_EVENT,4,2);
    }
}

/* Take ownership before debiting the post price. A successful purchase
   may stop the pass before any unaffordable slot counts as a miss. */
static void claim_posts(CaptainDecision *d) {
    for (unsigned i=0;i<FC_SKY_OUTPOSTS;i++) {
        unsigned policy=fc_get_u8(owner_of(d->actor)+PC_CAPTAIN_POLICY);
        unsigned post=PC_SESSION_OUTPOSTS+4*fc_sky_claim_slot(policy,i);
        uint32_t owner=field(post);
        int32_t available=owner?0:amount(PC_SESSION_CPU_POINTS);
        switch (fc_sky_post_action(owner,available,FC_SKY_OUTPOST_PRICE)) {
        case FC_POST_OWNED: break;
        case FC_POST_MISSED: ++d->missed_posts; break;
        case FC_POST_CLAIM: {
            if (!field(0x88)) {
                uint32_t controller=fc_get_u32(PC_CAPTAIN_ACTOR);
                uint32_t now=fc_get_u32(PC_MISSION_CLOCK);
                store(owner_of(controller)+PC_CAPTAIN_CLAIM_CLOCK,4,now);
            }
            store(mission()+post,4,team(d->actor));
            uint32_t balance=mission()+PC_SESSION_CPU_POINTS;
            store(balance,4,fc_sky_debit(fc_get_u32(balance),FC_SKY_OUTPOST_PRICE));
            if (amount(PC_SESSION_CPU_POINTS)<FC_SKY_OUTPOST_PRICE) return;
            break;
        }
        }
    }
}

/* Publish each queue before payment and each reservation after payment.
   Reacquire the session link for every publication. */
static void debit_points(uint32_t cost) {
    uint32_t p=mission()+PC_SESSION_CPU_POINTS;
    store(p,4,fc_sky_debit(fc_get_u32(p),cost));
}
static void reserve_units(unsigned queue,uint32_t count) {
    bool air=(queue&4)!=0;
    uint32_t p=mission()+queue;
    store(p,4,fc_get_u32(p)+count);
    debit_points(fc_sky_price(count,queue>=PC_SESSION_POST_ORDERS));
    p=mission()+(air?PC_SESSION_CPU_AIR:PC_SESSION_CPU_GROUND);
    store(p,4,fc_get_u32(p)+count);
}
static void order_batch(FcSkyDraw kind,unsigned queue,int32_t difficulty,uint32_t word,uint32_t event) {
    bool air=kind==FC_SKY_ESCORT_AIR;
    int32_t previous=amount(air?PC_SESSION_CPU_AIR:PC_SESSION_CPU_GROUND);
    FcSkyReservation order=fc_sky_reservation(kind,difficulty,word,event,previous);
    if (order.units>=order.minimum && fc_sky_signed(order.cost)<=amount(PC_SESSION_CPU_POINTS))
        reserve_units(queue,(uint32_t)order.units);
}
static void escort_orders(uint32_t actor,bool air) {
    for (unsigned i=0;i<2;i++) {
        if (field(PC_SESSION_OUTPOSTS+4*i)!=team(actor)) continue;
        uint32_t word=fc_random_primary();
        order_batch(air?FC_SKY_ESCORT_AIR:FC_SKY_ESCORT_GROUND,
                    PC_SESSION_POST_ORDERS+(air?4:0)+8*i,amount(PC_SESSION_LEVEL),word,0);
    }
}
static bool patrol_permitted(const CaptainDecision *d) {
    uint32_t owner=owner_of(d->actor);
    uint8_t policy=fc_get_u8(owner+PC_CAPTAIN_POLICY);
    bool bypass=policy<=1 && fc_sky_bypass_counter(policy,amount(PC_SESSION_LEVEL));
    if (!bypass) {
        if (d->missed_posts) return false;
        /* Category 3 counts admitted Dreadnoughts and releases.
           Paying for one leaves both counters unchanged. */
        uint32_t counters=owner+PC_ORDER_CPU_COUNTERS;
        uint32_t admitted=fc_get_u16(pc_order_counter(counters,2,PC_ORDER_CREATED));
        if (admitted<=fc_get_u16(pc_order_counter(counters,2,PC_ORDER_RELEASED))) return false;
    }
    return fc_sky_patrol_gate(field(PC_SESSION_LEVEL),amount(PC_SESSION_CPU_GROUND)).allowed;
}
static void patrol_ground(uint32_t actor) {
    for (unsigned i=0;i<2;i++) {
        if (field(PC_SESSION_OUTPOSTS+4*i)!=team(actor)) continue;
        int32_t level=amount(PC_SESSION_LEVEL);
        uint32_t word=fc_random_primary();
        order_batch(FC_SKY_PATROL_GROUND,PC_SESSION_POST_ORDERS+8*i,level,word,0);
    }
    if (field(0x88) || amount(PC_SESSION_LEVEL)>=5) {
        uint8_t other=fc_get_u8(owner_of(actor)+PC_CAPTAIN_OTHER);
        if (field(PC_SESSION_OUTPOSTS)!=other || field(PC_SESSION_OUTPOSTS+4)!=other) return;
    }
    if (amount(PC_SESSION_CPU_GROUND)>=2) return;
    int32_t level=amount(PC_SESSION_LEVEL);
    uint32_t word=fc_random_primary();
    order_batch(FC_SKY_PATROL_HOME,PC_SESSION_HOME_QUEUE,level,word,field(0x84));
}
static void patrol_orders(const CaptainDecision *d) {
    /* The special is paid before ground capacity is checked. A later
       mission request can still fail at the template's live limit. */
    if (!d->ranks[FC_SKY_FRIEND_28].handle) {
        FcSkyPatrolOrder order=fc_sky_patrol_special(field(PC_SESSION_CPU_POINTS));
        if (order.paid) {
            store(mission()+PC_SESSION_CPU_POINTS,4,order.balance);
            uint32_t queue=mission()+PC_SESSION_SPECIAL_QUEUE;
            store(queue,4,fc_get_u32(queue)+1);
        }
    }
    if (patrol_permitted(d)) patrol_ground(d->actor);
    if (fc_get_u8(owner_of(d->actor)+PC_CAPTAIN_POLICY) || amount(PC_SESSION_CPU_AIR)>=1) return;
    uint32_t word=fc_random_primary();
    int32_t n=fc_sky_seed_air(word,amount(PC_SESSION_CPU_AIR),amount(PC_SESSION_CPU_POINTS));
    if (n>0) reserve_units(PC_SESSION_HOME_QUEUE+4,(uint32_t)n);
}

static void defend_from_posts(uint32_t actor) {
    for (unsigned i=2;i<4;i++) {
        if (team(actor)!=field(PC_SESSION_OUTPOSTS+4*i)) continue;
        uint32_t word=fc_random_primary();
        FcSkyPostDefense order=fc_sky_post_defense(word,amount(PC_SESSION_CPU_AIR),amount(PC_SESSION_CPU_POINTS));
        if (order.units>0) reserve_units(PC_SESSION_POST_ORDERS+4+8*i,(uint32_t)order.units);
    }
}
static void defend_orders(const CaptainDecision *d) {
    if (fc_sky_ground_alert(amount(PC_SESSION_LEVEL),d->ranks,read_rank) &&
        amount(PC_SESSION_CPU_GROUND)<FC_SKY_UNIT_LIMIT && amount(PC_SESSION_CPU_POINTS)>0)
        reserve_units(PC_SESSION_HOME_QUEUE,1);

    uint32_t owner=owner_of(d->actor);
    uint32_t distance=(uint32_t)distance_from(d->actor,owner+PC_CAPTAIN_HOME);
    uint32_t level=field(PC_SESSION_LEVEL);
    bool close=fc_sky_signed(distance-(level<<16))<0x80000;
    if (amount(PC_SESSION_CPU_AIR)<fc_sky_signed(fc_shift_signed(level,2)+4)) {
        if (close) {
            int32_t quarter=fc_sky_signed(fc_shift_signed(field(PC_SESSION_LEVEL),2));
            uint32_t word=fc_random_primary();
            int32_t n=fc_sky_defend_air(quarter,word,amount(PC_SESSION_CPU_AIR),amount(PC_SESSION_CPU_POINTS));
            if (n>0) reserve_units(PC_SESSION_HOME_QUEUE+4,(uint32_t)n);
        }
        if (close || amount(PC_SESSION_CPU_AIR)<10) defend_from_posts(d->actor);
    }
    if (close && !d->ranks[FC_SKY_FRIEND_9_HIGH].handle) {
        uint32_t points=mission()+PC_SESSION_CPU_POINTS;
        uint32_t balance=fc_get_u32(points);
        uint32_t word=fc_random_primary();
        if (fc_sky_defense_special(balance,word)) {
            store(points,4,fc_sky_debit(balance,FC_SKY_SPECIAL_PRICE));
            uint32_t fortress=mission()+PC_SESSION_SPECIAL_QUEUE+4;
            store(fortress,4,fc_get_u32(fortress)+1);
        }
    }
}

static void place_orders(CaptainDecision *d) {
    uint32_t actor=d->actor;
    if (d->previous_mode!=mode(actor)) fc_refresh_captain_goal(actor);
    if (!aim(actor) && fc_get_u8(actor+PC_AIRCRAFT_CADENCE+PC_CADENCE_FIELD)!=4)
        fc_set_captain_aim(actor,0);
    if (mode(actor)==FC_SKY_DEFEND) defend_orders(d);
    else claim_posts(d);
    if (mode(actor)==FC_SKY_ESCORT) {
        escort_orders(actor,false);
        if (amount(PC_SESSION_CPU_GROUND)>11) escort_orders(actor,true);
    }
    if (mode(actor)==FC_SKY_PATROL) patrol_orders(d);
}

void fc_choose_captain_orders(uint32_t actor) {
#ifdef FC_TEST_FLIGHT
    fc_test_captain_decision(actor,0);
#endif
    /* One pass can leave defense, enter escort and return to patrol
       if the friendly units sit exactly on their scan boundaries. */
    CaptainDecision d={.actor=actor};
    scan_targets(&d);
    protect_home(&d);
    escort(&d);
    patrol_targets(&d);
    place_orders(&d);
#ifdef FC_TEST_FLIGHT
    fc_test_captain_decision(actor,1);
#endif
}
