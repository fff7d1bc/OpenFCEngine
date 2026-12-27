/* A numbered encounter can reacquire the same slot after a retry.
   The replacement shares the original actor number and low ID bits. */
#include <assert.h>
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/missions/native_region.h"
#include "gameplay/missions/regions.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include "resources/game_pool.h"

enum {
    REGION=0x10000, ACTOR=0x10100,
    KEY=REGION+PC_REGION_ACTOR, ID=REGION+PC_REGION_ACTOR_ID, DELAY=REGION+PC_REGION_DELAY,
    OLD=0x12340037, REPLACEMENT=0x56780037
};
static uint8_t arena[65536],world[65536],roster[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x4a]={world,sizeof world},[0x50]={roster,sizeof roster}
};
static unsigned draws,contacts;

uint32_t fc_random_primary(void) {
    /* A search publishes its result before drawing the next delay. */
    assert(fc_get_u32(KEY)==(draws?0:ACTOR));
    assert(fc_get_u32(ID)==REPLACEMENT);
    ++draws;
    return 3;
}

int fc_region_contact(uint32_t region,uint32_t actor) {
    assert(region==REGION && actor==ACTOR && draws==1);
    assert(fc_get_u32(KEY)==ACTOR && fc_get_u32(ID)==REPLACEMENT);
    assert(fc_get_u16(DELAY)==(contacts?0:1195));
    ++contacts;
    return 0;
}

void fc_pool_free(uint32_t key) { (void)key; assert(0); }

int main(void) {
    fc_set_u32(PC_REGION_HEAD,REGION);
    fc_set_u16(REGION+PC_REGION_FILTER,73);
    fc_set_u32(KEY,ACTOR);
    fc_set_u32(ID,OLD);
    fc_set_u32(PC_ACTIVE_COUNT,1);
    fc_set_u32(PC_ACTIVE_SLOTS,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_ID,REPLACEMENT);
    fc_set_u16(ACTOR+PC_ACTOR_NUMBER,73);
    fc_set_u8(ACTOR+PC_ACTOR_CLASS,FC_CLASS_AIRCRAFT);

    /* A stale link consumes this visit even with an overdue search. */
    fc_update_regions(8);
    assert(!fc_get_u32(KEY) && fc_get_u32(ID)==OLD);
    assert(fc_get_u16(DELAY)==600 && !draws && !contacts);
    fc_update_regions(600);
    assert(!fc_get_u16(DELAY) && !draws && !contacts);

    /* The next scan succeeds. Exact expiry still contacts the actor. */
    fc_update_regions(8);
    assert(contacts==1 && draws==1);
    fc_update_regions(1195);
    assert(contacts==2 && draws==1);

    /* With no active candidate a scan clears the slot, preserves the ID
       and schedules a single interval without charging this tick. */
    fc_set_u32(PC_ACTIVE_COUNT,0);
    fc_update_regions(8);
    assert(!fc_get_u32(KEY) && fc_get_u32(ID)==REPLACEMENT);
    assert(fc_get_u16(DELAY)==603 && contacts==2 && draws==2);
    return 0;
}
