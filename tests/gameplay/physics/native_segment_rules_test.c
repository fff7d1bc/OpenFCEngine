/* Player footprint selection and actor search without PC records. */
#include <assert.h>
#include "gameplay/actors/native_actor_selection.h"
#include "gameplay/physics/native_segment.h"

static void first_pass(void) {
    assert(fc_search_access(0)==FC_SEARCH_OPEN);
    assert(fc_search_access(1)==FC_SEARCH_BLOCKED);
    assert(fc_search_access(0x20000)==FC_SEARCH_NONPLAYER_ONLY);
    assert(fc_search_access(0x20001)==FC_SEARCH_BLOCKED);
    assert(fc_search_access(~0x20001u)==FC_SEARCH_OPEN);
    for (unsigned team=0;team<=UINT8_MAX;team++) {
        uint32_t mask=1u<<(team%32);
        assert(fc_actor_mask(team,mask) && !fc_actor_mask(team,~mask));
    }

    assert(fc_search_match(0)==FC_SEARCH_TAKE);
    assert(fc_search_match(1)==FC_SEARCH_SCORE);
    assert(fc_search_match(2)==FC_SEARCH_COUNT);
    assert(fc_search_match(3)==FC_SEARCH_SCORE);
    for (unsigned mode=4;mode<=UINT8_MAX;mode++)
        assert(fc_search_match(mode)==FC_SEARCH_ABORT);
    assert(fc_search_match(0x10000)==FC_SEARCH_ABORT);
    assert(fc_search_match(UINT32_MAX)==FC_SEARCH_ABORT);
}

static void random_populations(void) {
    /* A player counts three matches. Two more pass the identity and
       team tests alone, including the first actor in the second walk. */
    const struct { uint32_t id,flags,team; } actors[]={
        {0,0,3},{1,0,3},{0x80000000,0,3},{7,0,4},{0x10001,1,3},
        {9,0x20000,35},{10,0,3},{11,0,3},{INT32_MAX,0,3}
    };
    uint32_t population=0,ids[sizeof actors/sizeof *actors];
    unsigned length=0;
    for (unsigned i=0;i<sizeof actors/sizeof *actors;i++) {
        if (!fc_active_identity(actors[i].id) || actors[i].id==1) continue;
        if (!fc_actor_mask(actors[i].team,1u<<3)) continue;
        ids[length++]=actors[i].id;
        if (fc_search_access(actors[i].flags)==FC_SEARCH_OPEN) ++population;
    }
    assert(population==3 && length==5);
    FcSearchDraw first=fc_search_draw(UINT32_MAX,population,9);
    FcSearchDraw second=fc_search_draw(4,population,9);
    FcSearchDraw third=fc_search_draw(0xfffffffe,population,9);
    assert(first.rescan && first.ordinal==0 && ids[first.ordinal]==0x10001);
    assert(second.rescan && second.ordinal==1 && ids[second.ordinal]==9);
    assert(third.rescan && third.ordinal==2 && ids[third.ordinal]==10);

    /* A shorter list can run out before reaching the drawn ordinal. */
    for (int32_t count=-1;count<=2;count++) {
        FcSearchDraw draw=fc_search_draw(0x80000000,population,count);
        assert(draw.ordinal==2 && draw.rescan==(count>0));
    }
}

static void priority(void) {
    /* The initial signed priority is below even a zero low nibble. */
    assert(fc_search_rank_passes(FC_SEARCH_BEFORE_RANGE,0,-1));
    assert(fc_search_rank_passes(FC_SEARCH_NOT_CLOSER,0,-1));
    assert(!fc_search_rank_passes(FC_SEARCH_BEFORE_RANGE,15,0x10000));
    assert(fc_search_rank_passes(FC_SEARCH_NOT_CLOSER,0,INT32_MIN));
    for (unsigned byte=0;byte<=UINT8_MAX;byte++) {
        int32_t rank=fc_search_rank(byte);
        assert(rank==(int32_t)(byte%16));
        for (int32_t best=0;best<16;best++) {
            assert(fc_search_rank_passes(FC_SEARCH_BEFORE_RANGE,rank,best)==(rank>=best));
            assert(fc_search_rank_passes(FC_SEARCH_NOT_CLOSER,rank,best)==(rank>best));
        }
    }
}

static void footprint_walls(void) {
    /* At an axis-only corner the default is the last admitted wall,
       even when the first contact is right at the start. */
    FcWallSelection walk=fc_begin_footprint();
    assert(!fc_wall_nearer(&walk,544));
    assert(!fc_wall_nearer(&walk,0));

    /* A rejected diagonal in a previous cell still contributes its
       end side. A later diagonal supersedes it, including a negative
       or zero limit. Only strict improvements win a reverse scan. */
    fc_wall_diagonal(&walk,0x1cf1);
    assert(!fc_wall_nearer(&walk,0x1cf1));
    assert(fc_wall_nearer(&walk,544));
    assert(!fc_wall_nearer(&walk,544));
    assert(!fc_wall_nearer(&walk,545));
    assert(fc_wall_nearer(&walk,0));
    assert(!fc_wall_nearer(&walk,0));
    fc_wall_diagonal(&walk,8192);
    fc_wall_diagonal(&walk,0u-2u);
    assert(!fc_wall_nearer(&walk,0));
    fc_wall_diagonal(&walk,8192);
    fc_wall_diagonal(&walk,0);
    assert(!fc_wall_nearer(&walk,0));

    /* Different players and the next sweep cannot inherit the last
       sweep's nearest-wall limit. */
    fc_wall_diagonal(&walk,8192);
    FcWallSelection other=fc_begin_footprint();
    assert(!fc_wall_nearer(&other,0));
    assert(fc_wall_nearer(&walk,0));
}

int main(void) {
    footprint_walls();
    first_pass();
    random_populations();
    priority();
    return 0;
}
