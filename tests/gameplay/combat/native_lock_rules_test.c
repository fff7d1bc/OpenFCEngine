/* Player targeting from the first search through a change of occupant. */
#include "gameplay/combat/native_lock.h"
#include <assert.h>
#include <stdio.h>

enum { PILOT=1, PLAYER=2, SLOT=3 };

/* The square admits its edge. The distance comparison later in the
   scan rejects a probe exactly at the maximum. */
static void range_and_facing(void) {
    assert(fc_lock_axis(10,10)==0 && fc_lock_axis(-10,10)==0);
    assert(fc_lock_axis(11,10)==1 && fc_lock_axis(-11,10)==-1);
    assert(fc_lock_facing(8,0xffff0000u)==FC_LOCK_UNRESTRICTED);
    assert(fc_lock_facing(8,0xffff0001u)==FC_LOCK_NEAR);
    assert(fc_lock_facing(9,0)==FC_LOCK_TEST_DIRECTION);
    FcLockProjection p=fc_lock_project(65536,65536,0,-65536,0);
    assert(p.magnitude==65536 && p.projection==0u-65536);
}

/* Put the larger handle first. After the two contenders come a missed
   probe, a teammate, an empty slot, a blocked actor and an excluded one. */
static const uint32_t actors[]={101,100,102,103,104,105,106};
static struct Search {
    unsigned size,queries,source_reads;
    uint32_t distances[3],best_seen[3];
} search;

static uint32_t count(void) { return search.size; }
static uint32_t actor_at(uint32_t index) {
    assert(index<search.size);
    return actors[index];
}
static uint32_t team(uint32_t actor) {
    if (actor==PILOT) ++search.source_reads;
    return actor==PILOT || actor==103 ? 1:2;
}
static uint32_t identity(uint32_t actor) { return actor==104?0:actor; }
static uint32_t candidate_flags(uint32_t actor) { return actor==105?4:0; }
static uint32_t probe(uint32_t player,uint32_t actor,uint32_t index,uint32_t best,
                      uint32_t radius,uint32_t cutoff,uint32_t side,uint32_t bits) {
    assert(player==PILOT && index<3 && index==search.queries && actor==actors[index]);
    assert(radius==1000 && cutoff==9 && side==2 && !bits);
    search.best_seen[search.queries++]=best;
    search.size=7; /* More actors became visible during the first probe. */
    return search.distances[index];
}

static unsigned acquire(uint32_t first,uint32_t second) {
    static const FcLockList list={count,actor_at,team,identity,candidate_flags,probe};
    search=(struct Search){.size=1,.distances={first,second,UINT32_MAX}};
    FcLockScan result=fc_scan_locks(&list,PILOT,106,1000,9);
    assert(result.examined==7 && result.count==7);
    assert(search.source_reads==7 && search.queries==3);
    assert(search.best_seen[0]==1000);
    return result.winner;
}

static void acquisition(void) {
    assert(!acquire(1000,1001));
    assert(acquire(999,1000)==101);
    unsigned tied=acquire(500,500);
    assert(tied==101 && search.best_seen[1]==500 && search.best_seen[2]==500);
    unsigned closer=acquire(500,499);
    assert(closer==100 && search.best_seen[1]==500 && search.best_seen[2]==499);
    printf("Targets 101 then 100, both at 500 -> lock on %u by list order\n",tied);
    printf("Target 100 moves one unit closer -> lock on %u by distance\n",closer);
}

/* A lock belongs to one occupant of a slot. Changing the occupant at
   the same handle must not silently transfer the lock. */
static uint32_t flags,occupant,recorded,distance;
static unsigned reads;

static uint32_t read_flags(uint32_t slot) {
    assert(slot==SLOT && reads==0);
    ++reads;
    return flags;
}

static FcLockIdentity read_identity(uint32_t player,uint32_t slot) {
    assert(player==PLAYER && slot==SLOT && reads==1);
    ++reads;
    return (FcLockIdentity){occupant,recorded};
}

static uint32_t measure(uint32_t actor,uint32_t player,uint32_t slot) {
    assert(actor==PILOT && player==PLAYER && slot==SLOT && reads==2);
    ++reads;
    return distance;
}

static void check_retention(uint32_t target,int lost,unsigned expected_reads) {
    static const FcLockProbe probe={read_flags,read_identity,measure};
    reads=0;
    assert(fc_lock_expired(&probe,PILOT,PLAYER,target)==lost);
    assert(reads==expected_reads);
}

static void reuse(void) {
    occupant=recorded=42;
    flags=0;
    distance=0;
    check_retention(0,0,0);
    check_retention(SLOT,0,3);
    ++occupant;
    check_retention(SLOT,1,2);
    /* A fresh scan can bind the new identity. A failed range check
       subsequently drops even an exact identity match. */
    recorded=occupant;
    check_retention(SLOT,0,3);
    distance=UINT32_MAX;
    check_retention(SLOT,1,3);
    distance=INT32_MIN;
    check_retention(SLOT,1,3);
    distance=INT32_MAX;
    check_retention(SLOT,0,3);
    for (unsigned bit=0;bit<32;bit++) {
        flags=1u<<bit;
        int blocked=bit==0 || bit==17;
        check_retention(SLOT,blocked,blocked?1:3);
    }
}

static void cycling(void) {
    /* A manual miss remembers the target for the next scan. An
       automatic miss with a live target leaves the exclusion alone. */
    FcLockCycle manual=fc_lock_cycle(FC_LOCK_CYCLE,SLOT);
    assert(manual.remember_current && !manual.clear_on_success);
    manual=fc_lock_cycle(FC_LOCK_CYCLE,0);
    assert(manual.remember_current && !manual.clear_on_success);
    for (unsigned mode=1;mode<=UINT8_MAX;mode++) {
        FcLockCycle automatic=fc_lock_cycle(mode,SLOT);
        assert(!automatic.remember_current && automatic.clear_on_success);
        automatic=fc_lock_cycle(mode,0);
        assert(automatic.remember_current && automatic.clear_on_success);
    }
}

int main(void) {
    range_and_facing();
    acquisition();
    cycling();
    reuse();
}
