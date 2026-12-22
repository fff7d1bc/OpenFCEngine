/* Independent value checks. The offset witnesses are never used as
   views of live game data. */
#include <assert.h>
#include <stddef.h>
#include "gameplay/weapons/native_projectile.h"
#include "gameplay/weapons/native_weapon.h"
#include "gameplay/combat/rewrite_impact_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
typedef struct {
    uint8_t startup,override,reserved[2],channels[5][4],policy,other,alternate,pad;
} Aggregate;
FIELD(Aggregate,policy,PC_IMPACT_POLICY);
FIELD(Aggregate,alternate,PC_IMPACT_ALTERNATE);

typedef struct {
    uint8_t prefix[112];
    int16_t frame;
    uint8_t reserved,child_effect;
    uint32_t other;
    int32_t direction[3],speed;
    uint8_t common[24];
    int16_t spawn[3],range;
    int32_t previous[3],bank[3];
    uint32_t target_id,target,source,source_id;
    int16_t blast,acceleration,nominal;
    uint16_t spin;
    int16_t operand,timer;
    uint8_t subtype,selector,pad[2];
    uint32_t mode,options;
    struct {
        uint32_t table,clip,budget;
        int16_t frame,last;
        uint8_t controls[4];
    } anim;
} Projectile;
_Static_assert(sizeof(Projectile)==PC_FLIGHT_BYTES,"projectile size");
#define FLIGHT(member,name) FIELD(Projectile,member,PC_FLIGHT_##name)
FLIGHT(frame,FRAME);
FLIGHT(child_effect,CHILD_EFFECT);
FLIGHT(direction,DIRECTION);
FLIGHT(speed,SPEED);
FLIGHT(spawn[0],SPAWN_X);
FLIGHT(spawn[1],SPAWN_Y);
FLIGHT(spawn[2],SPAWN_Z);
FLIGHT(range,RANGE);
FLIGHT(previous,PREVIOUS);
FLIGHT(bank,BANK);
FLIGHT(target_id,TARGET_ID);
FLIGHT(target,TARGET);
FLIGHT(source,SOURCE);
FLIGHT(source_id,SOURCE_ID);
FLIGHT(blast,BLAST);
FLIGHT(acceleration,ACCELERATION);
FLIGHT(nominal,NOMINAL);
FLIGHT(spin,SPIN);
FLIGHT(operand,OPERAND);
FLIGHT(timer,TIMER);
FLIGHT(subtype,SUBTYPE);
FLIGHT(selector,SELECTOR);
FLIGHT(mode,MODE);
FLIGHT(options,OPTIONS);
FLIGHT(anim,ANIM);
FLIGHT(anim.clip,CLIP);
FLIGHT(anim.frame,ANIM_FRAME);

typedef struct { uint32_t value,count; } Draw;
static uint32_t draw(void *context) {
    Draw *d=context;
    ++d->count;
    return d->value++;
}
/* Why can two shots with different sources select different effects? */
static void player_impact(void) {
    assert(fc_impact_lookup(FC_CLASS_PLAYER).relation==FC_IMPACT_DIRECT);
    assert(fc_impact_lookup(FC_CLASS_PLAYER_PROXY).relation==FC_IMPACT_DIRECT);
    assert(fc_impact_lookup(FC_CLASS_SHOT).relation==FC_IMPACT_SHOT_OR_MINE_LINK);
    assert(!fc_impact_link_matches(FC_CLASS_PLAYER));
    assert(fc_impact_link_matches(FC_CLASS_PLAYER_PROXY));
    assert(fc_impact_lookup(FC_CLASS_MINE).relation==FC_IMPACT_SHOT_OR_MINE_LINK);
    assert(fc_impact_lookup(FC_CLASS_SPLIT).relation==FC_IMPACT_SPLIT_LINK);
    assert(fc_impact_lookup(FC_CLASS_COMPOUND_PART).relation==FC_IMPACT_NONE);

    /* Check the original branch slots independently of the names.
       Unlisted classes take slot 5 whenever the table is entered. */
    static const uint8_t slots[]={5,0,1,5,5,5,5,2,5,5,5,5,5,5,5,3,5,5,4};
    for (unsigned kind=0;kind<=UINT8_MAX;kind++) {
        FcImpactLookup lookup=fc_impact_lookup(kind);
        unsigned slot=kind<sizeof slots?slots[kind]:5;
        assert(lookup.slot==slot);
        assert((lookup.relation==FC_IMPACT_NONE)==(slot==5));
        assert(fc_impact_link_matches(kind)==(kind==18));
    }
}

static void impact_routes(void) {
    assert(PC_IMPACT_CATEGORIES==0x42bfc4 && PC_IMPACT_CLASSES==18);
    assert(PC_IMPACT_OWNER==192 && PC_IMPACT_SOURCE==200);
    assert(PC_IMPACT_SELECTOR==32);
    assert(pc_impact_aggregate(0x100)==0x4a0f70);
    assert(pc_impact_aggregate(255)==0x4a136c);
    assert(pc_impact_channel(256)==offsetof(Aggregate,channels[0]));
    assert(pc_impact_channel(4)==offsetof(Aggregate,channels[4]));
    assert(fc_impact_route(0x40000,0)==FC_IMPACT_ACTOR_EFFECT);
    assert(fc_impact_route(UINT32_MAX,2)==FC_IMPACT_ACTOR_EFFECT);
    assert(fc_impact_route(0,0)==FC_IMPACT_ALTERNATE_ONLY);
    assert(fc_impact_route(0,1)==FC_IMPACT_MASK);
    assert(fc_impact_route(0x80000,0x100)==FC_IMPACT_MASK);
    /* Check the packet writer and the impact reader together. Existing
       low-nibble state is unrelated to the selected channels. */
    for (unsigned kind=0;kind<256;++kind) {
        FcHitEffect hit=fc_hit_effect((uint8_t)kind);
        for (unsigned low=0;low<16;++low)
            assert(fc_impact_damage_mask((uint8_t)(hit.mark|low))==(kind&30));
    }
    for (unsigned flags=0;flags<256;flags++) {
        for (unsigned bits=0;bits<8;++bits) {
            uint32_t channel=0x100+(bits&1),variant=0x100+(bits&2);
            Draw d={0x80000000u+(bits>>2),0};
            int eligible=(flags%2==0) && !(bits&1) && (bits&2);
            assert(fc_impact_alternate(flags,channel,variant)==eligible);
            assert(fc_impact_choose(flags,channel,variant,draw,&d)==(eligible && (bits&4)));
            assert(d.count==(unsigned)eligible);
        }
    }
}

typedef struct {
    uint16_t mask,ids;
    uint8_t slot;
    int had_id,checked,retries,random,skip;
    unsigned n;
    uint8_t visited[6];
    Draw draw;
} Surface;
static void attempt(void *context,enum FcImpactPass pass) {
    Surface *s=context;
    assert(s->n<sizeof s->visited);
    unsigned channel;
    if (pass==FC_IMPACT_SELECTED) {
        assert(!s->checked && s->slot<5);
        channel=s->slot;
    } else {
        assert(s->checked && !s->had_id && s->retries==0);
        s->retries++;
        channel=0;
    }
    s->visited[s->n++]=(uint8_t)channel;
    int alt=fc_impact_choose(0,channel,s->random,draw,&s->draw);
    if (alt || (s->ids&(1u<<channel))) s->had_id=1;
    if (s->skip && !channel) s->slot=2;
}
static FcImpactCursor advance(void *context) {
    Surface *s=context;
    assert(!s->checked && s->slot<5);
    ++s->slot;
    s->mask>>=1;
    return (FcImpactCursor){s->mask,s->slot};
}
static int had_id(void *context) {
    Surface *s=context;
    assert(s->slot==5 && !s->checked);
    s->checked=1;
    return s->had_id;
}
static void impact_channels(void) {
    for (unsigned mask=0;mask<32;mask++) {
        for (unsigned ids=0;ids<32;ids++) {
            Surface s={.mask=mask|0xffe0,.ids=ids};
            FcImpactChannels ops={&s,attempt,advance,had_id};
            fc_impact_channels(s.mask,&ops);
            assert(s.checked && s.retries==!(mask&ids));
            unsigned count=0;
            for (unsigned bit=0;bit<5;bit++)
                if (mask&(1u<<bit)) assert(s.visited[count++]==bit);
            if (!(mask&ids)) assert(s.visited[count++]==0);
            assert(s.n==count);
        }
    }
    /* Channel zero initially chooses its empty regular ID. On retry
       the second draw chooses a populated alternate. */
    Surface retry={.mask=1,.random=1};
    FcImpactChannels ops={&retry,attempt,advance,had_id};
    fc_impact_channels(1,&ops);
    assert(retry.n==2 && retry.retries==1 && retry.had_id);
    assert(retry.draw.count==2);

    /* A callback edits the caller's cursor. The mask still shifts once. */
    Surface edited={.mask=7,.ids=1,.skip=1};
    ops.context=&edited;
    fc_impact_channels(7,&ops);
    assert(edited.n==3 && !edited.retries);
    assert(edited.visited[0]==0 && edited.visited[1]==3 && edited.visited[2]==4);
}

static void split_and_guidance(void) {
    assert(!fc_flight_splits(18,0x3000));
    assert(fc_flight_splits(18,0x3001));
    assert(!fc_flight_splits(18,UINT32_MAX));
    assert(!fc_flight_splits(3,0x3001));
    for (unsigned i=0;i<3;i++) {
        FcFlightCompanion child=fc_flight_companion(i);
        assert(child.exclude_previous==(i==1 || i==2));
        assert(child.fallback_previous==(i==1));
    }
    FcFlightSpread a=fc_flight_spread(0,UINT32_MAX,2,3);
    FcFlightSpread b=fc_flight_spread(1,1,2,3);
    FcFlightSpread c=fc_flight_spread(2,1,2,3);
    assert(a.x==8191 && a.y==2 && a.z==8195);
    assert(b.x==1u-8192 && b.y==2 && b.z==3u-8192);
    assert(c.x==1 && c.y==8194 && c.z==3);
    assert(fc_flight_stage(0)==FC_FLIGHT_ADVANCE);
    assert(fc_flight_stage(1)==FC_FLIGHT_TRACK);
    assert(fc_flight_stage(2)==FC_FLIGHT_LIFT);
    assert(fc_flight_stage(3)==FC_FLIGHT_TRACK);
    assert(fc_flight_stage(4)==FC_FLIGHT_ORIENT);
    assert(fc_flight_stage(UINT32_MAX)==FC_FLIGHT_ORIENT);
    assert(fc_flight_predict(2,1));
    assert(!fc_flight_predict(1,1));
    assert(!fc_flight_predict(UINT32_MAX,1));

    /* A second normalization in biased guidance can change the branch. */
    FcFlightAim blend=fc_flight_aim(100000,655360);
    FcFlightAim align=fc_flight_aim(100000,77278);
    assert(blend.steering==FC_FLIGHT_BLEND && blend.step==100000);
    assert(align.steering==FC_FLIGHT_ALIGN && align.step==77278);
    assert(fc_flight_aim(6,7).steering==FC_FLIGHT_BLEND);
    assert(fc_flight_aim(8,8).steering==FC_FLIGHT_ALIGN);
    FcFlightAim release=fc_flight_aim(8,7);
    assert(release.steering==FC_FLIGHT_RELEASE && release.step==7);
    assert(fc_flight_aim(0,UINT32_MAX).steering==FC_FLIGHT_RELEASE);
    assert(fc_flight_aim(UINT32_MAX,0).steering==FC_FLIGHT_BLEND);

    FcFlightClearance above=fc_flight_clearance(0x1800,0x1000);
    FcFlightClearance below=fc_flight_clearance(0x17ff,0x1000);
    assert(above.gap==0x800 && !above.raise);
    assert(below.gap==0x7ff && below.raise && below.raised_y==0x19ff);
    assert(fc_flight_clearance(UINT32_MAX,0).raise);
    assert(fc_flight_clearance(UINT32_MAX,0).raised_y==0x1ff);
    assert(!fc_flight_clearance(INT32_MIN,1).raise);
}

/* Independent signed arithmetic with wide temporaries. */
static int64_t signed32(uint32_t bits) {
    return bits<=INT32_MAX?(int64_t)bits:(int64_t)bits-INT64_C(0x100000000);
}
static uint32_t down(int64_t value,int divisor) {
    return (uint32_t)(value/divisor-(value%divisor<0));
}
static void movement(void) {
    const uint32_t v[]={0,1,2,7,8,15,16,31,32,-1,-3,-5,-33,-34,-32769,
                        0x55555555,INT32_MIN,INT32_MAX,UINT32_MAX};
    const unsigned n=sizeof v/sizeof *v;
    for (unsigned i=0;i<n;++i) {
        uint32_t speed=v[i];
        FcFlightDecay decay=fc_flight_decay(speed);
        int64_t half=signed32(speed)/2;
        assert(decay.speed==(uint32_t)half && decay.nominal==down(half,16));
        assert(decay.sign==(signed32(speed)<0?UINT32_MAX:0));
        FcFlightLift lift=fc_flight_lift(speed);
        int64_t triple=signed32((uint32_t)((signed32(speed)+32768)*3));
        assert(lift.vertical==(uint32_t)(triple/4));
        assert(lift.bias==(triple<0?3u:0u));
        assert(lift.before_shift==(uint32_t)(triple+lift.bias));
        for (unsigned j=0;j<n;++j) {
            uint32_t elapsed=v[j];
            assert(fc_flight_midpoint(speed,elapsed)==down(signed32(speed+elapsed),2));
            assert(fc_flight_animation(0,speed,elapsed)==0);
            assert(fc_flight_animation(1,speed,elapsed)==elapsed);
            assert(fc_flight_animation(2,speed,elapsed)==(uint32_t)((uint64_t)speed*elapsed));
            assert(fc_flight_animation(3,speed,elapsed)==0);
            assert(fc_flight_spin(speed,elapsed)==(speed+(uint64_t)elapsed*64)%4096);
            for (unsigned k=0;k<n;++k) {
                uint32_t acceleration=v[k],limit=v[(i+j+k)%n];
                int64_t product=signed32((uint32_t)((uint64_t)elapsed*acceleration));
                uint32_t candidate=(uint32_t)(signed32(speed)+product/16);
                FcFlightRate rate=fc_flight_rate(speed,elapsed,acceleration,limit);
                assert(rate.candidate==candidate && rate.limit==limit);
                assert(rate.bias==(product<0?15u:0u));
                assert(rate.capped==(signed32(candidate)>signed32(limit)));
            }
        }
    }
    assert(fc_flight_midpoint(0,-1)==UINT32_MAX);
    assert(fc_flight_spin(1024,60)==768);
}

static void projectile_kinds(void) {
    /* Index these expectations directly by the variant's kind byte.
       Alternate and moving requests have multiple distinct selectors. */
    static const uint8_t slots[]={
        12, 0, 0, 0, 1, 2, 3, 12, 4, 5, 12, 12, 12, 6, 12, 7, 12, 8, 9, 9, 10, 11
    };
    for (unsigned kind=0;kind<=255;kind++) {
        unsigned slot=fc_request_selector(kind);
        assert(slot==(kind<sizeof slots?slots[kind]:12));
        FcRequest expected=FC_REQUEST_DEFAULT;
        if ((kind>=1 && kind<=3) || kind==18 || kind==19 || kind==21) expected=FC_REQUEST_MOVING;
        if (kind==4 || kind==20) expected=FC_REQUEST_ALTERNATE;
        if (kind==5) expected=FC_REQUEST_BURST;
        if (kind==6) expected=FC_REQUEST_TIMED;
        if (kind==8) expected=FC_REQUEST_DROP;
        if (kind==9) expected=FC_REQUEST_ARC;
        if (kind==13) expected=FC_REQUEST_AREA;
        if (kind==15) expected=FC_REQUEST_FLASH;
        if (kind==17) expected=FC_REQUEST_QUEUE;
        assert(fc_request_route(slot)==expected);
        int special=kind==10 || kind==11 || kind==12 || kind==14;
        assert(fc_trigger_special(kind)==special);
        if (special) assert(expected==FC_REQUEST_DEFAULT);
    }
}

static void requests(void) {
    for (int i=INT16_MIN;i<=INT16_MAX;++i) {
        uint32_t limit=(uint32_t)(i*256);
        assert(!fc_flight_out_of_range(limit,(int16_t)i));
        assert(fc_flight_out_of_range(limit+1,(int16_t)i));
        assert(!fc_flight_out_of_range(limit-1,(int16_t)i));
        FcAreaLimit area=fc_area_limit((uint16_t)i);
        assert(area.value==(uint32_t)(i*8/5));
        assert(area.correction==(unsigned)(i<0));
        assert(area.before_adjustment==area.value-area.correction);
    }
    assert(!fc_area_available(20,20));
    assert(fc_area_available(20,19));
    assert(fc_area_available(0,UINT32_MAX));
    assert(!fc_area_available(INT32_MIN,INT32_MAX));
    const FcRequest routes[]={
        FC_REQUEST_MOVING,FC_REQUEST_ALTERNATE,FC_REQUEST_BURST,FC_REQUEST_TIMED,
        FC_REQUEST_DROP,FC_REQUEST_ARC,FC_REQUEST_AREA,FC_REQUEST_FLASH,FC_REQUEST_QUEUE,
        FC_REQUEST_MOVING,FC_REQUEST_ALTERNATE,FC_REQUEST_MOVING
    };
    for (unsigned i=0;i<256;++i) {
        FcRequest expected=i<12?routes[i]:FC_REQUEST_DEFAULT;
        assert(fc_request_route(i)==expected);
        int target=i==3 || (i>=18 && i<=21 && i!=20);
        assert(fc_request_uses_target(i)==target);
        assert(fc_request_uses_direction(i)==(target || i==1 || i==9));
        assert(fc_request_options((uint8_t)i)==((i&2?1u:0u)+(i&8?2u:0u)));
    }
}

int main(void) {
    player_impact();
    impact_routes();
    impact_channels();
    split_and_guidance();
    movement();
    projectile_kinds();
    requests();
    return 0;
}
