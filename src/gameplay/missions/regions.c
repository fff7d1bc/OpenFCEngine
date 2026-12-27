/* Class 95 encounters. A numbered region periodically selects the nearest
   eligible actor. Player regions instead read both live player slots. */
#include "regions.h"
#include "native_region.h"
#include "rewrite_region_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_actor_selection.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/native_commands.h"
#include "math/native_rng.h"
#include "resources/game_pool.h"
#include "platform/records.h"
#include "core/play_session.h"

static uint32_t nearest(uint32_t region,int16_t filter,unsigned count) {
    uint32_t best=0,distance=0;
    uint32_t x=fc_region_center((int16_t)fc_get_u16(region+PC_REGION_X));
    uint32_t z=fc_region_center((int16_t)fc_get_u16(region+PC_REGION_Z));
    for (unsigned i=0;i<count;i++) {
        uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4*i);
        if (!fc_active_identity(fc_get_u32(actor+PC_ACTOR_ID)) ||
            !fc_region_matches(fc_get_u16(actor+PC_ACTOR_NUMBER),filter) ||
            !fc_region_candidate(fc_get_u8(actor+PC_ACTOR_CLASS))) continue;
        FcRegionDistance d=fc_region_distance(fc_get_u32(actor+PC_ACTOR_X)-x,fc_get_u32(actor+PC_ACTOR_Z)-z);
        if (!best || fc_region_nearer(d,distance)) {
            best=actor;
            distance=d.distance;
        }
    }
    return best;
}

static int visit(uint32_t region,uint32_t elapsed,unsigned *index) {
    if (fc_get_u8(region+PC_REGION_PENDING)) return 1;
    if (fc_get_u8(region+PC_REGION_FLAGS)&FC_REGION_DISABLED) return 0;
    uint16_t filter=fc_get_u16(region+PC_REGION_FILTER);
    uint32_t actor;
    if (filter==FC_REGION_PLAYER_FILTER) {
        *index=0;
        actor=fc_get_u32(PC_PLAYER_ACTORS);
    } else {
        actor=fc_get_u32(region+PC_REGION_ACTOR);
        if (actor && fc_get_u32(region+PC_REGION_ACTOR_ID)!=fc_get_u32(actor+PC_ACTOR_ID)) {
            fc_set_u32(region+PC_REGION_ACTOR,0);
            fc_set_u16(region+PC_REGION_DELAY,FC_REGION_RETRY_TICKS);
            return 0;
        }
        uint16_t delay=fc_get_u16(region+PC_REGION_DELAY);
        if (fc_region_scan_due(delay,elapsed)) {
            int32_t count=(int32_t)fc_get_u32(PC_ACTIVE_COUNT);
            *index=count>0?(unsigned)count:0;
            uint32_t best=nearest(region,(int16_t)filter,*index);
            if (best!=actor) {
                fc_set_u32(region+PC_REGION_ACTOR,best);
                if (best) fc_set_u32(region+PC_REGION_ACTOR_ID,fc_get_u32(best+PC_ACTOR_ID));
            }
            /* Even an empty scan consumes one draw. A winner adds a second
               interval, and only then consumes this frame's time. */
            delay+=fc_region_scan_interval(fc_random_primary());
            fc_set_u16(region+PC_REGION_DELAY,delay);
            if (!best) return 0;
            delay+=FC_REGION_RETRY_TICKS;
            fc_set_u16(region+PC_REGION_DELAY,delay);
        }
        fc_set_u16(region+PC_REGION_DELAY,fc_region_countdown(delay,elapsed));
        actor=fc_get_u32(region+PC_REGION_ACTOR);
    }
    for (;;) {
        if (actor && fc_region_contact(region,actor)) return 1;
        /* The script can switch filters. A numbered scan advances this
           same index by the number of active slots it examined. */
        if (fc_get_u16(region+PC_REGION_FILTER)!=FC_REGION_PLAYER_FILTER) return 0;
        if (++*index>=2) return 0;
        actor=fc_get_u32(PC_PLAYER_ACTORS+4*(*index));
    }
}

void fc_update_regions(uint32_t elapsed) {
    uint32_t previous=0,region=fc_get_u32(PC_REGION_HEAD);
    unsigned index=0;
    while (region) {
        if (visit(region,elapsed,&index)) {
            fc_set_u32(previous?previous+PC_REGION_NEXT:PC_REGION_HEAD,fc_get_u32(region+PC_REGION_NEXT));
            fc_pool_free(region);
            /* A removed head ends this update. Otherwise use the live
               predecessor link after the release. */
            if (!previous) break;
        } else previous=region;
        region=fc_get_u32(previous+PC_REGION_NEXT);
    }
}
