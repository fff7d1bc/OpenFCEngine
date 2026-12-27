/* A wall on the next tile blocks sight but not range. Exercise both
   directions, a missed edge, the priority tie and the random rescan. */
#include "record_setup.h"
#include "gameplay/physics/terrain_ray.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/combat/actor_search.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "core/startup/native_initial_geometry.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include <assert.h>

enum {
    GRID=TEST_RECORD(0x5000), DIRECTORY=TEST_RECORD(0x6000), SECTION=TEST_RECORD(0x7000), SHOOTER=TEST_RECORD(0x9000),
    NEARBY=TEST_RECORD(0xa000), OTHER=TEST_RECORD(0xb000), MATERIAL=0x45
};
static void wall(void) {
    fc_set_u32(PC_TERRAIN_GRID,GRID);
    fc_set_u32(PC_TERRAIN_SECTIONS,DIRECTORY);
    fc_set_u32(GRID+PC_TERRAIN_WIDTH,2);
    fc_set_u32(GRID+PC_TERRAIN_HEIGHT,2);
    fc_set_u32(DIRECTORY,SECTION);
    fc_set_u8(SECTION+0x371,MATERIAL);
    for (unsigned i=0;i<17*17;i++) {
        fc_set_u8(SECTION+12+3*i,(uint8_t)-4);
        fc_set_u8(SECTION+13+3*i,4);
    }
    fc_set_u16(SECTION+0x3cc+2*16,1);
    fc_set_u32(SECTION+0x5d0,(108<<15)|(1<<13));
}

static void beam_corner(void) {
    /* The beam crosses the X wall at entry and the Z wall at exit.
       Distinct materials make it possible to check which face won. */
    uint32_t a[3]={8192,0,12000},b[3]={14000,0,8192},hit[3];
    fc_set_u8(SECTION+0x372,0x76);
    fc_set_u16(SECTION+0x3cc+2*17,2);
    for (unsigned order=0;order<2;order++) {
        fc_set_u32(SECTION+0x5d0+4*order,(108<<15)|(1<<13));
        fc_set_u32(SECTION+0x5d0+4*(1-order),(107<<15)|(2<<13));
        /* Regular queries still default to the last wall in the tile. */
        assert(fc_cast_ray(a,b,hit,NULL,1)==(order?(MATERIAL<<8|1):0x7602));
        assert(!memcmp(hit,order?a:b,sizeof hit));
        assert(fc_cast_player_beam(a,b,hit)==(MATERIAL<<8|1));
        assert(!memcmp(hit,a,sizeof a));
        assert(fc_cast_player_beam(b,a,hit)==0x7602);
        assert(!memcmp(hit,b,sizeof b));
    }
}

static void actor(unsigned index,uint32_t key,uint32_t x,unsigned rank) {
    fc_set_u32(PC_ACTIVE_SLOTS+4*index,key);
    fc_set_u32(key+PC_ACTOR_ID,index+1);
    fc_set_u8(key+PC_ACTOR_TEAM,1);
    fc_set_u8(key+PC_ACTOR_DAMAGE_KIND,rank);
    fc_set_u32(key+PC_ACTOR_X,x);
    fc_set_u32(key+PC_ACTOR_Z,1000);
    fc_set_u32(key+PC_ACTOR_BOUND_CENTER,x);
    fc_set_u32(key+PC_ACTOR_CENTER_Z,1000);
}
int main(void) {
    unsigned char *world=fc_test_world_begin();
    assert(world);
    fc_geo_terrain(world);
    wall();
    uint32_t from[]={100,0,1000},to[]={20000,0,1000},hit[3]={0},top=0;
    assert(fc_cast_ray(from,to,hit,&top,0)==(MATERIAL<<8|1));
    assert(hit[0]==8192 && !hit[1] && hit[2]==1000 && top==1024);
    FcWallSelection walls=fc_begin_footprint();
    assert(fc_cast_footprint(&walls,to,from,hit)==(MATERIAL<<8|1));
    from[1]=to[1]=1024;
    assert(!fc_cast_ray(from,to,hit,&top,0) && hit[1]==0 && top==1024);
    to[0]=UINT32_MAX;
    assert(!fc_cast_ray(from,to,NULL,NULL,1));

    fc_set_u32(PC_ACTIVE_COUNT,3);
    actor(0,SHOOTER,100,0);
    actor(1,NEARBY,4000,1);
    actor(2,OTHER,20000,2);
    FcTargetQuery search={4,1,FC_SEARCH_RANGE,65536,0xffff0000u,0};
    assert(fc_find_target(SHOOTER,search)==NEARBY);
    search.prefer_priority=1;
    assert(fc_find_target(SHOOTER,search)==OTHER);
    search.mode=FC_SEARCH_VISIBLE;
    assert(fc_find_target(SHOOTER,search)==NEARBY);
    /* A blocked first slot is omitted from the count. It still wins
       ordinal zero on the second pass. Exactly one draw is consumed. */
    fc_set_u32(NEARBY+PC_ACTOR_FLAGS,1);
    search.mode=FC_SEARCH_RANDOM;
    fc_random_seed(134);
    fc_random_primary();
    FcRandomState expected=*fc_random_state();
    fc_random_seed(134);
    assert(fc_find_target(SHOOTER,search)==NEARBY);
    assert(!memcmp(&expected,fc_random_state(),sizeof expected));
    fc_set_u32(OTHER+PC_ACTOR_FLAGS,1);
    assert(!fc_find_target(SHOOTER,search));
    assert(!memcmp(&expected,fc_random_state(),sizeof expected));
    beam_corner();
    fc_game_storage_end();
    return 0;
}
