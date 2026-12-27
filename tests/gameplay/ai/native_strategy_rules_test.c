/* Standalone boundaries for the ordered Sky Captain scan. Values come
   from the two PC decision traces. The game adapter is not linked. */
#include "gameplay/ai/sky_captain_rules.h"
#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>

#define COUNT(a) (sizeof(a)/sizeof((a)[0]))

static void distance_and_wrap(void) {
    assert(fc_sky_signed(0)==0 && fc_sky_signed(UINT32_MAX)==-1);
    assert(fc_sky_signed(0x7fffffffu)==INT32_MAX);
    assert(fc_sky_signed(0x80000000u)==INT32_MIN);
    /* Five and three are the lengths in either direction. A half unit
       on the shorter side rounds up. Internal level 9 adds no penalty. */
    assert(fc_sky_planar(5,3)==7);
    assert(fc_sky_opponent_score(0u-3,0u-5,9)==7);
    assert(fc_sky_planar(0x80000000u,0)==-1073741824);
    assert(fc_sky_planar(0x80000000u,0x80000000u)==1073741824);
}

static void classes(void) {
    const int32_t distances[] = {INT32_MIN,-1,0,0x67fff,0x68000,0x68001,0x77fff,0x78000,
        0x78001,0x7ffff,0x80000,0x80001,0x8ffff,0x90000,0x90001,0x1fffff,0x200000,INT32_MAX};
    const uint8_t kinds[] = {0,1,5,6,8,9,28,36,255};
    for (unsigned i=0;i<COUNT(distances);++i)
    for (unsigned j=0;j<COUNT(kinds);++j)
    for (unsigned damage=0;damage<=255;++damage)
    for (unsigned own=0;own<2;++own) {
        uint8_t kind=kinds[j];
        int32_t d=distances[i];
        FcSkySight ally=fc_sky_friendly(kind,damage,d);
        FcSkySight home=fc_sky_home(kind,damage,d,own);
        FcSkyChoice a=FC_SKY_NO_TARGET,b=FC_SKY_NO_TARGET;
        unsigned weight=0,base=0;
        if (kind==5 && d<425985) { a=FC_SKY_FRIEND_5;weight=1; }
        if (kind==28 && d<491521) { a=FC_SKY_FRIEND_28;weight=10; }
        if (kind==9 && damage>9) a=FC_SKY_FRIEND_9_HIGH;
        if (kind==5 && d<=524288) b=FC_SKY_HOME_5;
        if (kind==28 && d<=589824) b=FC_SKY_HOME_28;
        if (kind==9) b=damage>9 ? FC_SKY_HOME_9_HIGH : FC_SKY_HOME_9_LOW;
        if (kind==8 && own && d<=2097151) base=1;
        assert(ally.slot==a && ally.weight==weight);
        assert(home.slot==b && home.weight==base);
        assert(fc_sky_heavy_opponent(damage)==(damage<=9 ? FC_SKY_OP_9_LOW : FC_SKY_OP_9_HIGH));
    }
}

static void ordered(void) {
    /* Count each improving peer, including two later displaced. */
    const uint8_t classes[]={5,5,5,5,5,28,28,28,28,9};
    const int32_t distances[]={0x68000,0x68000,9,10,8,0x78001,0x78000,4,4,7};
    const unsigned totals[]={1,1,2,2,3,3,13,23,23,23};
    FcSkyRank ranks[FC_SKY_CANDIDATES]={0};
    unsigned threats=0;
    for (unsigned i=0;i<COUNT(classes);++i) {
        FcSkySight s=fc_sky_friendly(classes[i],10,distances[i]);
        if (s.slot!=FC_SKY_NO_TARGET) {
            FcSkyRank *r=ranks+s.slot;
            if (fc_sky_improves(r->handle,r->score,distances[i])) {
                *r=(FcSkyRank){i+1,distances[i]};
                threats+=s.weight;
            }
        }
        assert(threats==totals[i]);
    }
    assert(ranks[FC_SKY_FRIEND_5].handle==5 && ranks[FC_SKY_FRIEND_28].handle==8);
    assert(ranks[FC_SKY_FRIEND_9_HIGH].handle==10);
    /* Each neutral turret spends a draw. Ties leave the perturbed score.
       The first contender wins even when the unused score field is stale. */
    const uint32_t draws[]={0xffff,0x400a,0x8000,0x4002,0xffff};
    const int32_t values[]={1000,1010,1011,1011,1012};
    const int32_t expected[]={1000,1010,1010,1011,1012};
    const uint32_t winner[]={1,1,1,4,5};
    FcSkyRank turret={0,INT32_MAX};
    for (unsigned i=0;i<COUNT(draws);++i) {
        turret.score=fc_sky_signed(fc_sky_capture_score((uint32_t)turret.score,draws[i]));
        if (fc_sky_improves(turret.handle,turret.score,values[i])) turret=(FcSkyRank){i+1,values[i]};
        assert(turret.handle==winner[i] && turret.score==expected[i]);
    }
    assert(fc_sky_capture_score(0xfffffff0u,0xffffu)==0x3fefu);
    assert(fc_sky_capture_score(0x7fffffffu,0xc001u)==0x80000000u);
    for (uint32_t level=0;level<=10;++level) {
        assert(fc_sky_opponent_score(7,4,level)==(uint32_t)(9+(9-(int)level)*4096));
        assert(fc_sky_opponent_score(0xfffffffeu,3,level)==(uint32_t)(4+(9-(int)level)*4096));
    }
    assert(fc_sky_opponent_score(0,0,UINT32_MAX)==40960u);
}

static void orders(void) {
    const int32_t scores[]={INT32_MIN,-1,0,1,2,9,10,425983,425984,491519,491520,INT32_MAX};
    for (unsigned mask=0;mask<4;++mask)
    for (unsigned i=0;i<COUNT(scores);++i)
    for (unsigned j=0;j<COUNT(scores);++j)
    for (unsigned n=0;n<COUNT(scores);++n) {
        FcSkyRank dreadnought={mask&1,scores[i]},tank={mask&2,scores[j]};
        int32_t count=scores[n];
        FcSkyChoice defend=count<10 ? FC_SKY_PLAYER : FC_SKY_NO_TARGET;
        if (tank.handle) defend=FC_SKY_HOME_5;
        if (dreadnought.handle && (!tank.handle || tank.score>=dreadnought.score)) defend=FC_SKY_HOME_28;
        assert(fc_sky_protect(dreadnought,tank,count)==defend);
        FcSkyChoice follow=FC_SKY_NO_TARGET;
        if (tank.handle && tank.score<=425983) follow=FC_SKY_FRIEND_5;
        if (dreadnought.handle && dreadnought.score<=491519) follow=FC_SKY_FRIEND_28;
        assert(fc_sky_escort(dreadnought,tank)==follow);
        for (unsigned mode=0;mode<256;++mode) {
            unsigned next=mode;
            if (mask || (mode!=1 && count<=9)) next=2;
            assert(fc_sky_after_scan(mode,mask!=0,count)==next);
            next=mode;
            if (mode!=2 && count>1) next=1;
            assert(fc_sky_after_threats(mode,count)==next);
        }
    }
}

/* Patrol picks a class first. The tank's lower score does not put it
   ahead of a qualifying Dreadnought or a wounded player. */
static void patrol_priority(void) {
    FcSkyRank ranks[FC_SKY_CANDIDATES]={
        [FC_SKY_PLAYER]={11, 40},
        [FC_SKY_OP_28]={12, 40},
        [FC_SKY_OP_5]={13, 1},
        [FC_SKY_NEUTRAL_36]={14, 2}
    };
    for (int health=25;health>=24;--health) {
        FcSkyPursuit pursuit=fc_sky_pursuit(ranks,fc_sky_wounded(health,100));
        assert(!pursuit.fallback && pursuit.target==(health==25?FC_SKY_OP_28:FC_SKY_PLAYER));
        printf("Player at %d/100 health -> pursue %s\n",health,
               pursuit.target==FC_SKY_OP_28?"Dreadnought":"player");
    }
    assert(!fc_sky_wounded(25,101) && fc_sky_wounded(24,101));
    ranks[FC_SKY_PLAYER].score=0x50000;
    assert(fc_sky_pursuit(ranks,true).target==FC_SKY_OP_28);
    ranks[FC_SKY_PLAYER].score--;
    assert(fc_sky_pursuit(ranks,true).target==FC_SKY_PLAYER);

    /* Each score exactly on its limit fails the strict test. */
    ranks[FC_SKY_OP_28].score=0x50000;
    assert(fc_sky_pursuit(ranks,false).target==FC_SKY_OP_5);
    ranks[FC_SKY_OP_5].score=0x40000;
    assert(fc_sky_pursuit(ranks,false).target==FC_SKY_NEUTRAL_36);
    ranks[FC_SKY_NEUTRAL_36].score=0x60000;
    ranks[FC_SKY_OP_9_LOW]=(FcSkyRank){15,1};
    ranks[FC_SKY_OP_36]=(FcSkyRank){16,1};
    ranks[FC_SKY_OP_9_HIGH]=(FcSkyRank){17,1};
    assert(fc_sky_pursuit(ranks,false).target==FC_SKY_OP_9_LOW);
    ranks[FC_SKY_OP_9_LOW].score=0x30000;
    assert(fc_sky_pursuit(ranks,false).target==FC_SKY_OP_36);
    ranks[FC_SKY_OP_36].score=0x50000;
    assert(fc_sky_pursuit(ranks,false).target==FC_SKY_OP_9_HIGH);
    ranks[FC_SKY_OP_9_HIGH].score=0x30000;
    /* Outside every cutoff, either class 36 target beats none. */
    assert(fc_sky_pursuit(ranks,false).target==FC_SKY_NEUTRAL_36);
    ranks[FC_SKY_NEUTRAL_36].handle=0;
    assert(fc_sky_pursuit(ranks,false).target==FC_SKY_OP_36);
    ranks[FC_SKY_OP_36].handle=0;
    FcSkyPursuit empty=fc_sky_pursuit(ranks,false);
    assert(empty.target==FC_SKY_NO_TARGET && !empty.fallback);
}

static void turret_priority(void) {
    /* With both turrets exactly at their limits, the neutral one wins
       the fallback. Move just the enemy inside, then both inside. */
    FcSkyRank ranks[FC_SKY_CANDIDATES]={
        [FC_SKY_NEUTRAL_36]={1,0x60000},
        [FC_SKY_OP_36]={2,0x50000}
    };
    FcSkyPursuit result=fc_sky_pursuit(ranks,false);
    assert(result.target==FC_SKY_NEUTRAL_36 && result.fallback);
    ranks[FC_SKY_OP_36].score--;
    result=fc_sky_pursuit(ranks,false);
    assert(result.target==FC_SKY_OP_36 && !result.fallback);
    ranks[FC_SKY_NEUTRAL_36].score--;
    result=fc_sky_pursuit(ranks,false);
    assert(result.target==FC_SKY_NEUTRAL_36 && !result.fallback);
    ranks[FC_SKY_NEUTRAL_36].handle=0;
    result=fc_sky_pursuit(ranks,false);
    assert(result.target==FC_SKY_OP_36 && !result.fallback);

    /* A sole enemy turret can win either way, even with no change of target. */
    ranks[FC_SKY_OP_36].score++;
    result=fc_sky_pursuit(ranks,false);
    assert(result.target==FC_SKY_OP_36 && result.fallback);
    ranks[FC_SKY_OP_36].score++;
    result=fc_sky_pursuit(ranks,false);
    assert(result.target==FC_SKY_OP_36 && result.fallback);
}

static void escort_boundary(void) {
    FcSkySight ally=fc_sky_friendly(28,0,0x78000);
    assert(ally.slot==FC_SKY_FRIEND_28 && ally.weight==10);
    assert(fc_sky_after_threats(FC_SKY_PATROL,ally.weight)==FC_SKY_ESCORT);
    assert(fc_sky_after_threats(FC_SKY_DEFEND,ally.weight)==FC_SKY_DEFEND);
    FcSkyRank dreadnought={1,0x78000}, tank={2,0x68000};
    assert(fc_sky_escort(dreadnought,tank)==FC_SKY_NO_TARGET);
    tank.score--;
    assert(fc_sky_escort(dreadnought,tank)==FC_SKY_FRIEND_5);
    dreadnought.score--;
    assert(fc_sky_escort(dreadnought,tank)==FC_SKY_FRIEND_28);
}

static unsigned reads;
static uint32_t aimed_actor(const FcSkyRank *ranks,FcSkyChoice key) {
    assert(!ranks);
    assert(key==(reads?FC_SKY_OP_5:FC_SKY_OP_28));
    ++reads;
    return key==FC_SKY_OP_28?12:13;
}

static void course_and_aim(void) {
    /* Only these three actors suppress a new player range check. */
    assert(!fc_sky_keep_aim(0,11,0,aimed_actor) && !reads);
    assert(fc_sky_keep_aim(11,11,0,aimed_actor) && !reads);
    assert(fc_sky_keep_aim(12,11,0,aimed_actor) && reads==1);
    reads=0;
    assert(fc_sky_keep_aim(13,11,0,aimed_actor) && reads==2);
    reads=0;
    assert(!fc_sky_keep_aim(14,11,0,aimed_actor) && reads==2);
    FcSkyTargets target={.movement_state=1,.default_delay=17};
    FcSkyRef player={3,12}, dreadnought={7,45};
    assert(fc_sky_move(&target,dreadnought));
    assert(fc_sky_aim(&target,player,2)==FC_SKY_AIM);
    assert(target.movement.handle==7 && target.weapon.handle==3);
    /* Restoring the default team selector leaves the current aim intact. */
    assert(fc_sky_aim(&target,(FcSkyRef){0},2)==FC_SKY_RESTORE_TEAM);
    assert(target.selected_team==2 && target.delay==17 && target.weapon.handle==3);
    assert(target.movement.handle==7 && !target.movement_state);
}

int main(void) {
    distance_and_wrap();
    classes();
    ordered();
    orders();
    patrol_priority();
    turret_priority();
    escort_boundary();
    course_and_aim();
    return 0;
}
