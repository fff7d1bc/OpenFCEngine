/* Actor selection runs in active list order. It may inspect the entire
   list again after the random draw, including actors skipped for access. */
#include "actor_search.h"
#include "targeting.h"
#include "gameplay/actors/native_actor_selection.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/terrain_ray.h"
#include "math/native_rng.h"
#include "platform/records.h"

static int matches(uint32_t actor,FcTargetQuery query) {
    switch (query.field) {
    case 1: return fc_get_u8(actor+PC_ACTOR_CLASS)==query.value;
    case 2: return fc_get_u16(actor+PC_ACTOR_NUMBER)==query.value;
    case 3: return fc_get_u8(actor+PC_ACTOR_GROUP)==query.value;
    case 4: return fc_get_u8(actor+PC_ACTOR_TEAM)==query.value;
    case 5: return fc_actor_mask(fc_get_u8(actor+PC_ACTOR_TEAM),query.value);
    case 7: return (fc_get_u16(actor+PC_ACTOR_NUMBER)&0x4000)!=0;
    default: return 0;
    }
}

static uint32_t random_match(FcTargetQuery query,uint32_t source_id,uint32_t population) {
    if (!population) return 0;
    uint32_t draw=fc_random_primary();
    int32_t count=(int32_t)fc_get_u32(PC_ACTIVE_COUNT);
    FcSearchDraw pick=fc_search_draw(draw,population,count);
    if (!pick.rescan) return 0;
    for (int32_t i=0;i<count;i++) {
        uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
        uint32_t id=fc_get_u32(actor+PC_ACTOR_ID);
        if (!fc_active_identity(id) || id==source_id) continue;
        if (matches(actor,query) && !pick.ordinal--) return actor;
    }
    return 0;
}

static int eligible(uint32_t actor,uint32_t source,uint32_t source_id) {
    uint32_t id=fc_get_u32(actor+PC_ACTOR_ID);
    if (!fc_active_identity(id) || id==source_id || actor==source) return 0;
    enum FcSearchAccess access=fc_search_access(fc_get_u32(actor+PC_ACTOR_FLAGS));
    if (access==FC_SEARCH_BLOCKED) return 0;
    return access==FC_SEARCH_OPEN || fc_get_u8(source+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER;
}

static int32_t priority(uint32_t actor) {
    return (int32_t)fc_search_rank(fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND));
}

uint32_t fc_find_target(uint32_t source,FcTargetQuery query) {
    if (query.mode==FC_SEARCH_SELF) return source;
    uint32_t source_id=fc_get_u32(source+PC_ACTOR_ID);
    enum FcSearchAction action=fc_search_match(query.mode);
    int32_t best=-1;
    uint32_t winner=0,limit=query.range,population=0;
    for (int32_t i=0;i<(int32_t)fc_get_u32(PC_ACTIVE_COUNT);i++) {
        uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
        if (!eligible(actor,source,source_id) || !matches(actor,query)) continue;
        if (action==FC_SEARCH_TAKE) return actor;
        if (action==FC_SEARCH_ABORT) return 0;
        if (action==FC_SEARCH_COUNT) {
            ++population;
            continue;
        }
        /* Always use the original radius. A higher priority actor may
           displace a nearer candidate even at exactly the same range. */
        if (query.prefer_priority && !fc_search_rank_passes(FC_SEARCH_BEFORE_RANGE,priority(actor),best))
            continue;
        uint32_t distance=fc_target_distance(source,actor,query.range,query.cutoff);
        if ((int32_t)distance<0) continue;
        if ((int32_t)distance>=(int32_t)limit &&
            (!query.prefer_priority || !fc_search_rank_passes(FC_SEARCH_NOT_CLOSER,priority(actor),best)))
            continue;
        if (query.mode!=FC_SEARCH_RANGE &&
            fc_cast_ray(fc_game_pointer(source+PC_ACTOR_BOUND_CENTER),
                        fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER),NULL,NULL,0)) continue;
        limit=distance;
        winner=actor;
        if (query.prefer_priority) best=priority(actor);
    }
    if (query.mode==FC_SEARCH_RANDOM) return random_match(query,source_id,population);
    return winner;
}
