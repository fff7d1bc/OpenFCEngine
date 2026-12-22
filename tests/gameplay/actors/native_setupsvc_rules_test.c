/* Rules with no dependence on the lifted PC machine or original files.
   The paired call fixtures separately exercise their register adapters. */
#include "gameplay/actors/native_setupsvc.h"
#include "gameplay/physics/native_contact_bounds.h"
#include "gameplay/weapons/native_weapon.h"
#include <assert.h>

static void use_conditions(void) {
    static const enum FcUseCondition direct[]={
        FC_USE_CLASS,FC_USE_NUMBER,FC_USE_GROUP,FC_USE_TEAM,
        FC_USE_TEAM_MASK,FC_USE_REQUEST,FC_USE_PROXY_SHOT,FC_USE_PROXY_AS_PLAYER
    };
    for (unsigned code=0;code<=UINT8_MAX;code++) {
        assert(fc_use_condition(code)==(code>=1 && code<=8?direct[code-1]:FC_USE_REQUEST));
        assert(fc_use_class_with_proxy(code)==(code==18?1:code));
        assert(fc_use_accepts_number(code)==(code!=21));
    }

    /* A tagged number and a sign-extended request can have the same low
       halfword and opposite outcomes. A matching low byte is insufficient. */
    assert(fc_use_matches(0x7fff,INT16_MAX));
    assert(!fc_use_matches(0x8000,INT16_MIN));
    assert(fc_use_matches(0xffff8000u,INT16_MIN));
    assert(!fc_use_matches(0xffff,-1));
    assert(fc_use_matches(UINT32_MAX,-1));
    /* Direct and fallback conditions compare the whole request first.
       A nonzero request can match without asking for a player scan. */
    assert(!fc_use_matches(0x10001,1));
    assert(!fc_use_matches(0x100,0));
    assert(fc_use_matches(0x100,256) && !fc_use_checks_players(0x100));
    assert(fc_use_matches(0xffffff00u,-256) && !fc_use_checks_players(0xffffff00u));
    assert(fc_use_matches(0x180,384) && fc_use_checks_players(0x180));
    assert(fc_use_matches(1,1) && fc_use_checks_players(1));
}

static void use_team_masks(void) {
    for (unsigned team=0;team<=UINT8_MAX;team++) {
        uint32_t bit=1u<<(team%32);
        assert(fc_use_team_mask(UINT32_MAX,team)==bit);
        assert(fc_use_team_mask(~bit,team)==0);
    }
    /* For team zero a cleared bit permits the match. Team one with its
       bit set compares against two. Both outcomes differ from membership. */
    assert(fc_use_matches(0,(int16_t)fc_use_team_mask(0xfffffffeu,0)));
    assert(!fc_use_matches(0,(int16_t)fc_use_team_mask(1,0)));
    assert(!fc_use_matches(1,(int16_t)fc_use_team_mask(2,1)));
}

static unsigned source_reads;
static uint8_t source_class;
static uint8_t use_shot_source(void) {
    source_reads++;
    return source_class;
}

static void use_projectiles(void) {
    source_class=18;
    assert(!fc_use_proxy_shot(1,use_shot_source) && !source_reads);
    assert(fc_use_proxy_shot(2,use_shot_source) && source_reads==1);
    source_class=1;
    assert(!fc_use_proxy_shot(2,use_shot_source) && source_reads==2);
    source_class=0;
    assert(!fc_use_proxy_shot(2,use_shot_source) && source_reads==3);
}

typedef struct {
    uint32_t player[2],busy,replacement;
    unsigned identities[2],checks[2];
} UseRoster;
static UseRoster roster;

static uint32_t use_occupant(unsigned slot) {
    assert(slot<2);
    roster.identities[slot]++;
    uint32_t player=roster.player[slot];
    if (!slot && roster.replacement) roster.player[slot]=roster.replacement;
    return player;
}

static int use_blocked(unsigned slot) {
    assert(slot<2);
    roster.checks[slot]++;
    return roster.player[slot] && roster.player[slot]==roster.busy;
}

static void use_players(void) {
    const FcUsePlayers players={use_occupant,use_blocked};
    roster=(UseRoster){.player={10,20},.busy=20};
    assert(fc_use_players_ready(10,1,&players));
    assert(roster.identities[0]==1 && roster.identities[1]==1);
    assert(roster.checks[0]==1 && !roster.checks[1]);

    /* The second slot blocks a proxy even if the proxy matched class 1. */
    roster=(UseRoster){.player={0,20},.busy=20};
    assert(!fc_use_players_ready(10,18,&players));
    assert(!roster.identities[0] && !roster.identities[1]);
    assert(roster.checks[0]==1 && roster.checks[1]==1);

    /* The identity read sees 10. The busy check must see its replacement
       and stop before either read of the other occupied slot. */
    roster=(UseRoster){.player={10,10},.busy=20,.replacement=20};
    assert(!fc_use_players_ready(10,1,&players));
    assert(roster.identities[0]==1 && !roster.identities[1]);
    assert(roster.checks[0]==1 && !roster.checks[1]);
}

static void rig_responses(void) {
    /* Each column gives the requested action and the only slot that
       can block it. Policy bit one suppresses the low-health column. */
    static const struct {
        uint8_t mode;
        FcRigResponse low,normal;
    } cases[]={
        {0,{FC_RIG_RETREAT,FC_RIG_NO_CHECK},{FC_RIG_ENGAGE,FC_RIG_NO_CHECK}},
        {1,{FC_RIG_RETREAT,FC_RIG_NO_CHECK},{FC_RIG_RETARGET,FC_RIG_CURRENT}},
        {2,{FC_RIG_RETREAT,FC_RIG_SAVED},   {FC_RIG_KEEP,FC_RIG_NO_CHECK}},
        {3,{FC_RIG_RETREAT,FC_RIG_NO_CHECK},{FC_RIG_KEEP,FC_RIG_NO_CHECK}},
        {4,{FC_RIG_KEEP,FC_RIG_NO_CHECK},   {FC_RIG_KEEP,FC_RIG_NO_CHECK}},
        {255,{FC_RIG_RETREAT,FC_RIG_NO_CHECK},{FC_RIG_KEEP,FC_RIG_NO_CHECK}}
    };
    assert(!fc_rig_can_react(-1) && fc_rig_can_react(0));
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];i++) {
        for (unsigned policy=0;policy<=255;policy++) {
            FcRigResponse r=fc_rig_response(-1,cases[i].mode,policy);
            assert(r.action==FC_RIG_KEEP && r.check==FC_RIG_NO_CHECK);
            FcRigResponse low=policy&2?cases[i].normal:cases[i].low;
            r=fc_rig_response(0,cases[i].mode,policy);
            assert(r.action==low.action && r.check==low.check);
            r=fc_rig_response(4,cases[i].mode,policy);
            assert(r.action==low.action && r.check==low.check);
            r=fc_rig_response(5,cases[i].mode,policy);
            assert(r.action==cases[i].normal.action && r.check==cases[i].normal.check);
        }
    }
    for (uint32_t high=0;high<256;high++) {
        uint32_t flags=(high<<24)|0x0055aa23;
        assert(fc_rig_retreat_flags(flags)==(((high&0xf0)<<24)|0x0a55aa23));
    }
}

static void rig_priorities(void) {
    assert(!fc_rig_priority(FC_RIG_CURRENT,0,15,0).accept);
    assert(fc_rig_priority(FC_RIG_SAVED,0,0,15).accept);
    /* Check every pair, including equal low nibbles on distinct actors
       when already retreating. Higher damage bits never break a tie. */
    for (unsigned a=0;a<256;a++) {
        for (unsigned b=0;b<256;b++) {
            FcRigPriority current=fc_rig_priority(FC_RIG_CURRENT,1,a,b);
            FcRigPriority saved=fc_rig_priority(FC_RIG_SAVED,1,a,b);
            assert(current.attacker==a%16 && current.incumbent==b%16);
            assert(saved.attacker==a%16 && saved.incumbent==b%16);
            assert(current.accept==(a%16>b%16) && saved.accept==current.accept);
        }
    }
}

static void refill_limits(void) {
    assert(fc_supply_scale(145,0).scaled==145);
    assert(fc_supply_scale(145,1).scaled==181);
    assert(fc_supply_scale(145,2).scaled==217);
    assert(fc_supply_scale(145,3).scaled==9999);
    assert(fc_supply_scale(145,4).scaled==145);
    assert(fc_supply_scale((uint32_t)-5,1).scaled==(uint32_t)-7);
    FcAmmoRefill r=fc_ammo_refill(145,145,-1);
    assert(r.already_full && !r.add && !r.fill);
    r=fc_ammo_refill(144,145,-1);
    assert(!r.already_full && !r.add && r.fill);
    r=fc_ammo_refill(144,145,0);
    assert(!r.already_full && r.add && !r.fill && r.subtotal==144);
    r=fc_ammo_refill(144,145,1);
    assert(!r.already_full && r.add && !r.fill && r.subtotal==145);
    r=fc_ammo_refill(144,145,2);
    assert(!r.already_full && r.add && r.fill && r.subtotal==146);
    r=fc_ammo_refill(32766,32767,2);
    assert(!r.already_full && r.add && !r.fill && r.subtotal==INT16_MIN);
}

static void pickup_edges(void) {
    assert(fc_inside_extent(0,1));
    assert(!fc_inside_extent(0,0));
    assert(!fc_inside_extent(10,10));
    assert(!fc_inside_extent((uint32_t)-10,10));
    assert(fc_inside_extent((uint32_t)-9,10));
    assert(fc_inside_extent(0x80000000u,1));
}

static void pickup_intervals(void) {
    /* Pre-clamp values include an odd divisor, a wrapped product and
       arithmetic rounding on a negative non-integral result. */
    static const struct {
        int32_t rate;
        uint32_t scale,product;
        int32_t ticks;
    } cases[]={
        {0,0,0,0},{1,0,0,0},{-1,0,0,0},{2,0x80000000u,0,0},
        {7,0x2aaaaaaa,0xffffff38u,-1},{-7,0x2aaaaaaa,0xffffff38u,0},
        {65536,65536,19660800,300},{65538,65534,19660200,299},
        {-65538,65534,19660200,-300},{INT32_MAX,2,600,0},{INT32_MIN,0,0,0}
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];i++) {
        FcPickupPeriod p=fc_pickup_period(cases[i].rate);
        assert(p.scale==cases[i].scale && p.product==cases[i].product);
        assert((int32_t)p.ticks==cases[i].ticks && p.clamp==(cases[i].ticks<=0));
    }

    FcPickupStep s=fc_pickup_step(9,10);
    assert(!s.due && !s.count && s.remaining==9);
    s=fc_pickup_step(10,10);
    assert(s.due && s.count==1 && !s.remaining);
    s=fc_pickup_step(35,10);
    assert(s.due && s.count==3 && s.remaining==5);
    s=fc_pickup_step(UINT32_MAX+17u,10);
    assert(s.due && s.count==1 && s.remaining==6);
    s=fc_pickup_step(INT32_MAX+1u,10);
    assert(!s.due && s.remaining==0x80000000u);
    s=fc_pickup_step(17,0);
    assert(s.due && !s.count && s.remaining==17);
    s=fc_pickup_step(-1,0);
    assert(!s.due && s.remaining==UINT32_MAX);
    s=fc_pickup_step(17,-5);
    assert(s.due && (int32_t)s.count==-3 && s.remaining==2);
}

static void pickup_recipients(void) {
    assert(fc_pickup_recipient(1,1,1)==FC_PICKUP_PERSONAL);
    assert(fc_pickup_recipient(1,2,0)==FC_PICKUP_PERSONAL);
    assert(fc_pickup_recipient(0,2,0)==FC_PICKUP_SHARED_HEALTH);
    assert(fc_pickup_recipient(0,3,0)==FC_PICKUP_SHARED_HEALTH);
    assert(fc_pickup_recipient(0,1,0)==FC_PICKUP_NONE);
    assert(fc_pickup_recipient(0,-1,0)==FC_PICKUP_NONE);
    assert(fc_pickup_recipient(0,2,1)==FC_PICKUP_NONE);
    assert(fc_pickup_recipient(0,2,0x100)==FC_PICKUP_NONE);

    FcPickupAmount a=fc_pickup_amount(1,UINT32_MAX,3);
    assert(a.full_health && a.ammo==UINT32_MAX);
    a=fc_pickup_amount(1,0x80000000u,0);
    assert(a.full_health && a.ammo==0x80000000u);
    a=fc_pickup_amount(1,7,3);
    assert(!a.full_health && a.health==7 && a.ammo==7);
    a=fc_pickup_amount(0,UINT32_MAX,3);
    assert(!a.full_health && a.health==6 && a.ammo==3);
    a=fc_pickup_amount(0,0,0x80000001u);
    assert(!a.full_health && a.health==2 && a.ammo==0x80000001u);
    for (unsigned flags=0;flags<4;flags++) {
        FcPickupTimers t=fc_pickup_timers(0x30200ff|(flags<<18));
        assert(t.blink==(flags&1?13500:0));
        assert(t.protection==(flags&2?6000:0));
    }
}

typedef struct {
    uint32_t payload;
    unsigned reads,count,bit[8],remaining[8];
} PickupLog;

static uint32_t read_payload(void *context) {
    PickupLog *log=context;
    log->reads++;
    return log->payload;
}

static void receive_supply(void *context,enum FcAmmoBank bank,unsigned slot,unsigned mask) {
    PickupLog *log=context;
    assert(log->reads==(bank==FC_AMMO_BOOST));
    assert(slot<4 && log->count<8);
    log->bit[log->count]=(bank==FC_AMMO_PRIMARY?0:4)+slot;
    log->remaining[log->count++]=mask;
}

static void pickup_supplies(void) {
    /* The callback sees only its own bank, including both fourth bits.
       A refill may replace the high nibble before the second pass. */
    for (unsigned bits=0;bits<256;bits++) {
        PickupLog log={.payload=0xffffff00u|(bits^0x0f)};
        FcPickupSupplies ops={&log,read_payload,receive_supply};
        unsigned end=fc_pickup_supplies(0xffffff00u|(bits^0xf0),&ops);
        unsigned n=0,boost_end=0;
        for (unsigned i=0;i<8;i++) {
            if (!(bits&(1u<<i))) continue;
            unsigned bank=i<4?bits%16:bits/16;
            assert(n<log.count && log.bit[n]==i);
            assert(log.remaining[n]==bank>>(i%4));
            if (i>=4) boost_end=i-3;
            n++;
        }
        assert(log.reads==1 && log.count==n && end==boost_end);
    }
}

static void surface_frame_order(void) {
    assert(fc_video_surface_action(0,0,0)==FC_SURFACE_WAIT);
    assert(fc_video_surface_action(0,1,0)==FC_SURFACE_SHOW);
    assert(fc_video_surface_action(1,1,1)==FC_SURFACE_SHOW);
    assert(fc_video_surface_action(1,1,0)==FC_SURFACE_EXPIRE);
    assert(fc_video_surface_action(1,0,1)==FC_SURFACE_EXPIRE);
}

static void captain_difficulty(void) {
    /* Each row lists the equipment bits and speed adjustment, then the
       number of quarters removed or eighths added to a signed maximum. */
    static const struct {
        unsigned first,second;
        int32_t speed;
        int quarters,eighths;
        uint16_t at_301;
    } cases[]={
        {6,6,-6144,3,0,76}, {2,6,-4096,3,0,76}, {2,6,-2048,2,0,151},
        {2,2,    0,2,0,151},{2,2, 1056,1,0,226},{2,2, 2112,1,0,226},
        {2,2, 3168,0,0,301},{2,0, 4224,0,0,301},{2,0, 5280,0,1,338},
        {2,0, 6336,0,2,375}
    };
    for (unsigned flags=0;flags<=UINT16_MAX;flags++) {
        uint16_t base=fc_captain_base_flags(flags);
        assert((base&0x27)==0x20 && (base&0xffd8)==(flags&0xffd8));
    }
    for (unsigned level=0;level<sizeof cases/sizeof cases[0];level++) {
        FcCaptainDifficulty d=fc_captain_difficulty(level);
        assert(d.first_bits==cases[level].first && d.second_bits==cases[level].second);
        assert((int32_t)d.speed_delta==cases[level].speed);
        int quarters=cases[level].quarters,eighths=cases[level].eighths;
        assert((d.health==FC_CAPTAIN_REDUCE)==(quarters>0));
        assert((d.health==FC_CAPTAIN_RAISE)==(eighths>0));
        assert((d.health==FC_CAPTAIN_UNSCALED)==(level==6 || level==7));
        assert(fc_captain_health(d.health,level,301).value==cases[level].at_301);

        /* Signed division truncates toward zero. Correct its remainder
           to get an independent floor oracle for every halfword. */
        for (int32_t hp=INT16_MIN;hp<=INT16_MAX;hp++) {
            int divisor=quarters?4:8;
            int part=hp/divisor-(hp%divisor<0);
            FcCaptainHealth h=fc_captain_health(d.health,level,hp);
            assert(h.steps==(unsigned)(quarters+eighths));
            assert(h.portion==(h.steps?part:0));
            assert(h.value==(uint16_t)(hp+part*(eighths-quarters)));
        }
    }
}

static void initial_force_budget(void) {
    for (unsigned draw=0;draw<4;draw++) {
        FcHomeForces first=fc_initial_home_forces(0,draw);
        assert(!first.ground && !first.air && first.write_air);
        for (unsigned difficulty=1;difficulty<=9;difficulty++) {
            FcHomeForces f=fc_initial_home_forces(difficulty,draw);
            assert(f.ground+f.air==10);
            assert(f.write_air==(f.ground!=10));
            assert(f.ground==fc_initial_home_forces(difficulty,draw+4).ground);
        }
    }
    assert(fc_initial_home_forces(9,0).air==10);
    assert(fc_initial_home_forces(10,0).air==10);
    assert(fc_initial_home_forces(UINT32_MAX,3).ground==3);
    assert(fc_initial_home_forces(1,2).ground==10);
    assert(fc_initial_home_forces(1,3).ground==10);
}

int main(void) {
    use_conditions();
    use_team_masks();
    use_projectiles();
    use_players();
    rig_responses();
    rig_priorities();
    refill_limits();
    pickup_edges();
    pickup_intervals();
    pickup_recipients();
    pickup_supplies();
    surface_frame_order();
    captain_difficulty();
    initial_force_budget();
    return 0;
}
