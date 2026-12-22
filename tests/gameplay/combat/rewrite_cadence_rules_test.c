/* Actor fire control, independent of the runtime and game data.
   The records below are offset witnesses, never live memory views. */
#include <assert.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "gameplay/combat/native_cadence.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
typedef struct {
    uint8_t key,action;
    int16_t charges,reserved,burst,rest,shot;
    int16_t amount,spread,mine_radius,speed,acceleration,reach,mine_lifetime;
    uint8_t point_effect,source_effect,other[2],channel,last;
    uint32_t descriptors[4];
} FireConfig;
_Static_assert(sizeof(FireConfig)==PC_FIRE_CONFIG_BYTES,"fire config size");
FIELD(FireConfig,key,PC_FIRE_KEY);
FIELD(FireConfig,action,PC_FIRE_ACTION);
FIELD(FireConfig,charges,PC_FIRE_CHARGES);
FIELD(FireConfig,burst,PC_FIRE_BURST_SIZE);
FIELD(FireConfig,rest,PC_FIRE_REST_TICKS);
FIELD(FireConfig,shot,PC_FIRE_SHOT_TICKS);
FIELD(FireConfig,amount,PC_SHOT_AMOUNT);
FIELD(FireConfig,spread,PC_SHOT_SPREAD);
FIELD(FireConfig,mine_radius,PC_SHOT_MINE_RADIUS);
FIELD(FireConfig,speed,PC_SHOT_PREDICTION_RATE);
FIELD(FireConfig,acceleration,PC_SHOT_ACCELERATION);
FIELD(FireConfig,reach,PC_SHOT_REACH);
FIELD(FireConfig,mine_lifetime,PC_SHOT_MINE_LIFETIME);
FIELD(FireConfig,point_effect,PC_SHOT_POINT_EFFECT);
FIELD(FireConfig,source_effect,PC_SHOT_SOURCE_EFFECT);
FIELD(FireConfig,channel,PC_SHOT_CHANNEL);
FIELD(FireConfig,descriptors,PC_FIRE_DESCRIPTORS);

typedef struct {
    int16_t key;
    uint16_t flags;
    uint8_t mode,field;
    int16_t value,acquire,retain,range,period;
} Aim;
FIELD(Aim,key,PC_AIM_KEY);
FIELD(Aim,flags,PC_AIM_FLAGS);
FIELD(Aim,mode,PC_AIM_SCAN_MODE);
FIELD(Aim,field,PC_AIM_FIELD);
FIELD(Aim,value,PC_AIM_VALUE);
FIELD(Aim,acquire,PC_AIM_ACQUIRE_ARC);
FIELD(Aim,retain,PC_AIM_RETAIN_ARC);
FIELD(Aim,range,PC_AIM_RANGE);
FIELD(Aim,period,PC_AIM_PERIOD);

typedef struct {
    uint32_t config;
    uint8_t flags[2],field,mode;
    int16_t value,range;
    int32_t acquire,retain;
    int16_t period,countdown;
    uint32_t target,id;
    int16_t charges;
    uint8_t pending;
    int8_t socket;
    int16_t ticks,shots;
} Control;
_Static_assert(sizeof(Control)==PC_CADENCE_BYTES,"control size");
#define CONTROL(member,name) FIELD(Control,member,PC_CADENCE_##name)
CONTROL(config,CONFIG);
CONTROL(flags,FLAGS);
CONTROL(flags[1],FLAGS_HIGH);
CONTROL(field,FIELD);
CONTROL(mode,SCAN_MODE);
CONTROL(value,VALUE);
CONTROL(range,RANGE);
CONTROL(acquire,ACQUIRE);
CONTROL(retain,RETAIN);
CONTROL(period,PERIOD);
CONTROL(countdown,COUNTDOWN);
CONTROL(target,TARGET);
CONTROL(id,TARGET_ID);
CONTROL(charges,CHARGES);
CONTROL(pending,PENDING);
CONTROL(socket,SOCKET);
CONTROL(ticks,TICKS);
CONTROL(shots,SHOTS);

static void commands_and_capacity(void) {
    assert(pc_fire_config(0)==0x4a2cb8);
    assert(pc_fire_config(16)==PC_CADENCE_CONFIG_COUNT);
    assert(pc_fire_config(UINT32_MAX)==0x4a2c88); /* failed lookup in init */
    assert(PC_CADENCE_CAPACITY==PC_ACTIVE_COUNT+4);
    assert(PC_CADENCE_SCRIPT==156);
    /* Reserved commands 36 and 37 are classified but do nothing.
       Preserve each command's numeric identity at the observation hooks. */
    assert(FC_CADENCE_ENABLE==0 && FC_CADENCE_AIM==1);
    assert(FC_CADENCE_SELECT==2 && FC_CADENCE_SKIP==3);
    for (unsigned i=0;i<256;++i) {
        FcCadenceInstruction ins=fc_cadence_command(i);
        assert(ins.classified==(i>=30 && i<=38));
        switch (i) {
        case 30: assert(ins.command==FC_CADENCE_ENABLE); break;
        case 31: case 32: case 33: case 34: case 35:
            assert(ins.command==FC_CADENCE_AIM); break;
        case 38: assert(ins.command==FC_CADENCE_SELECT); break;
        default: assert(ins.command==FC_CADENCE_SKIP); break;
        }
        assert(!fc_cadence_command(0x100+i).classified);
    }
    assert(!fc_cadence_command(UINT32_MAX).classified);
    assert(!fc_cadence_room(22,13).allowed);
    assert(fc_cadence_room(23,13).allowed);
    assert(!fc_cadence_room(0,1).allowed);
    FcCadenceRoom wrap=fc_cadence_room(3,0xfffffff8u);
    assert(wrap.available==11 && wrap.allowed);
    assert(!fc_cadence_room(0x80000012u,3).allowed);
    assert(fc_cadence_room(0x80000002u,3).allowed);
}

/* Urban Jungle class 8, template Csac 18. Weapon key 3 refers to Cact 4.
   The one-shot burst has a long rest and no delay between shots. */
static void urban_jungle_turret(void) {
    static const char *const action[]={
        [FC_CADENCE_WAIT]="wait", [FC_CADENCE_SHOT]="shot ready", [FC_CADENCE_REARM]="refill"
    };
    FireConfig weapon={.key=3,.burst=1,.rest=601,.shot=0};
    Control state={.ticks=600};
    FcCadenceStep step=fc_cadence_step(state.shots,state.ticks,weapon.rest,0);
    assert(step.action==FC_CADENCE_WAIT);
    printf("%d units -> %s\n",(int)state.ticks,action[step.action]);
    ++state.ticks;
    step=fc_cadence_step(state.shots,state.ticks,weapon.rest,0);
    assert(step.action==FC_CADENCE_REARM);
    printf("%d units -> %s\n",(int)state.ticks,action[step.action]);
    state.ticks-=fc_cadence_delay(step.action,weapon.rest,NULL,NULL).ticks;
    state.shots=weapon.burst;
    assert(state.ticks==0 && !fc_cadence_clip_remainder(state.ticks,weapon.shot));
    /* On the next eligible call, even zero extra time is enough. */
    step=fc_cadence_step(state.shots,state.ticks,weapon.shot,0);
    assert(step.action==FC_CADENCE_SHOT && !step.remaining);
    printf("Next eligible call with %d extra units -> %s\n",(int)state.ticks,action[step.action]);
    assert(fc_pose_scan_due(0) && fc_cadence_scan(0,1)==FC_CADENCE_COUNTING);
    assert(fc_cadence_scan(-1,1)==FC_CADENCE_SEARCH);
}

static void burst(void) {
    FcCadenceStep step=fc_cadence_step(1,7,8,0x20);
    assert(step.action==FC_CADENCE_WAIT && step.remaining==1 && !step.alternate);
    step=fc_cadence_step(1,8,8,0x20);
    assert(step.action==FC_CADENCE_SHOT && !step.remaining && step.alternate);
    step=fc_cadence_step(5,INT16_MAX,1,0xffdf);
    assert(step.action==FC_CADENCE_SHOT && step.remaining==4 && !step.alternate);
    step=fc_cadence_step(0,8,8,0x20);
    assert(step.action==FC_CADENCE_REARM && !step.alternate);
    assert(fc_cadence_step(-1,1,2,0).action==FC_CADENCE_WAIT);
    assert(fc_cadence_step(-1,-5,-5,0).action==FC_CADENCE_REARM);
    assert(fc_cadence_step(1,-6,-5,0).action==FC_CADENCE_WAIT);
    assert(fc_cadence_step(1,-4,-5,0).action==FC_CADENCE_SHOT);
    assert(fc_cadence_step(1,(int16_t)(INT16_MAX+1),1,0).action==FC_CADENCE_WAIT);
    assert(!fc_cadence_clip_remainder(8,8));
    assert(!fc_cadence_clip_remainder(-1,0));
    assert(fc_cadence_clip_remainder(8,7));
    assert(fc_cadence_clip_remainder(0,-1));
    assert(fc_cadence_next_socket(0)==1 && fc_cadence_next_socket(1)==0);
    assert(fc_cadence_next_socket(2)==255 && fc_cadence_next_socket(255)==2);
}

typedef struct {
    enum FcCadenceAction action;
    uint32_t span,value,count;
} Draw;

static uint32_t draw(void *context,enum FcCadenceAction action,uint32_t span) {
    Draw *calls=context;
    assert(calls->count==0 && calls->action==action && calls->span==span);
    ++calls->count;
    return calls->value;
}

static void intervals(void) {
    for (int units=INT16_MIN;units<=INT16_MAX;++units) {
        uint32_t magnitude=(uint32_t)(units<0?-units:units);
        uint32_t scaled=magnitude*4096/218;
        FcCadenceTime time=fc_cadence_time((int16_t)units);
        assert(time.whole==(units<0?0u-scaled:scaled));
        assert(time.negative==(unsigned)(units<0));
        for (int shot=0;shot<2;++shot) {
            enum FcCadenceAction action=shot?FC_CADENCE_SHOT:FC_CADENCE_REARM;
            uint32_t value=shot?UINT32_MAX:0;
            Draw calls={action,magnitude,value,0};
            FcCadenceDelay delay=fc_cadence_delay(action,(int16_t)units,draw,&calls);
            assert(delay.randomized==(units<0) && calls.count==(unsigned)(units<0));
            if (units<0) {
                uint32_t remainder=value-(value/magnitude)*magnitude;
                assert(delay.half==(magnitude>>1));
                assert(delay.ticks==remainder+(magnitude>>1));
            } else assert(delay.ticks==magnitude && !delay.half);
        }
    }
    Draw maximum={FC_CADENCE_SHOT,32768,UINT32_MAX,0};
    assert(fc_cadence_delay(FC_CADENCE_SHOT,INT16_MIN,draw,&maximum).ticks==49151);
    Draw odd={FC_CADENCE_REARM,3,7,0};
    assert(fc_cadence_delay(FC_CADENCE_REARM,-3,draw,&odd).ticks==2);
}

static void retention(void) {
    assert(fc_cadence_scan(0,1)==FC_CADENCE_COUNTING);
    assert(fc_cadence_scan(0,0)==FC_CADENCE_COUNTING);
    assert(fc_cadence_scan(-1,1)==FC_CADENCE_SEARCH);
    assert(fc_cadence_scan(-1,0)==FC_CADENCE_CLAMP);
    assert(fc_cadence_scan((int16_t)(INT16_MIN-1),1)==FC_CADENCE_COUNTING);
    for (unsigned high=0;high<256;++high) {
        assert(fc_cadence_retention(0,high)==((high&64)?FC_CADENCE_KEEP:FC_CADENCE_CLEAR));
        assert(fc_cadence_retention(1,high)==((high&64)?FC_CADENCE_VERIFY:FC_CADENCE_PUBLISH));
    }
    uint32_t id=0xcafe1234u;
    assert(fc_cadence_same_generation(id,id));
    for (unsigned bit=0;bit<32;++bit) assert(!fc_cadence_same_generation(id,id^(1u<<bit)));
    assert((0xc026&FC_CADENCE_SCRIPT_NUMBER)==38);
}

/* A script reached in the lookup can change both refresh policy and
   the saved target. Observe which questions were asked and when. */
typedef struct {
    int valid,refresh,hit,after_refresh,after_target;
    unsigned n;
    char log[8];
} AimChecks;
static int check(void *context,enum FcCadenceQuery query) {
    AimChecks *c=context;
    assert(c->n+1<sizeof c->log);
    switch (query) {
    case FC_CADENCE_VALIDATE: c->log[c->n++]='v'; return c->valid;
    case FC_CADENCE_MUST_REFRESH: c->log[c->n++]='r'; return c->refresh;
    case FC_CADENCE_LOOKUP:
        c->log[c->n++]='l';
        c->valid=c->after_target;
        c->refresh=c->after_refresh;
        return c->hit;
    case FC_CADENCE_MAY_RETAIN: c->log[c->n++]='k'; return c->refresh;
    case FC_CADENCE_HAS_TARGET: c->log[c->n++]='t'; return c->valid;
    }
    assert(0);
    return 0;
}
static void aim(uint8_t field,AimChecks checks,int expected,const char *order) {
    assert(fc_cadence_aim(field,check,&checks)==expected);
    assert(!strcmp(checks.log,order));
}
static void pending_shot(void) {
    aim(0,(AimChecks){0},1,"");
    aim(1,(AimChecks){.valid=1},1,"vr");
    aim(1,(AimChecks){.hit=1},1,"vl");
    aim(1,(AimChecks){.valid=1,.refresh=1,.hit=1},1,"vrl");
    aim(2,(AimChecks){.valid=1,.refresh=1,.after_target=1},0,"vrlk");
    aim(2,(AimChecks){.valid=1,.refresh=1,.after_refresh=1},0,"vrlkt");
    aim(3,(AimChecks){.after_refresh=1,.after_target=1},1,"vlkt");
    aim(255,(AimChecks){0},0,"vlk");
}

int main(void) {
    assert(pc_shot_field(0x1000,PC_SHOT_ACCELERATION)==0x1008);
    assert(pc_shot_field(0x1000,PC_SHOT_MINE_LIFETIME)==0x100c);
    assert(pc_shot_field(0x1000,PC_SHOT_CHANNEL)==0x1012);
    commands_and_capacity();
    urban_jungle_turret();
    burst();
    intervals();
    retention();
    pending_shot();
    return 0;
}
