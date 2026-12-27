/* Automatic effects at level start, damage effects and script requests. */
#include "actor_effects.h"
#include "effect_request.h"
#include "effect_update.h"
#include "native_effectsvc.h"
#include "native_genservice.h"
#include "rewrite_effect_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/native_projectile.h"
#include "gameplay/weapons/weapon_effects.h"
#include "platform/records.h"
#include "resources/effect_catalogue.h"
#include "resources/game_pool.h"

static int persistent_effect(uint32_t definition) {
    if (!fc_get_u16(definition+PC_FX_DEF_REPEATS) &&
        (int16_t)fc_get_u16(definition+PC_FX_DEF_PERIOD)>0) return 1;
    unsigned kind=fc_get_u8(definition+PC_FX_DEF_KIND);
    switch (fc_effect_route(kind).timing) {
    case FC_EFFECT_INTERVAL:
        if (fc_get_u16(definition+0x48)) return 0;
        break;
    case FC_EFFECT_DURATION: break;
    default: return 0;
    }
    return !fc_get_u32(definition+0x20);
}

static void mark_persistent(unsigned bank,uint8_t id) {
    uint32_t control=fc_effect_control(id,bank);
    fc_set_u8(control,fc_get_u8(control)|4);
}

/* A path that enters a cycle makes every successor along that path
   persistent. Include the lead-in after the root, and the root itself
   only if a successor comes back to it. A new root can join an earlier
   path. Stamp each step again so its cycle is still detected. */
static void classify_bank(unsigned bank) {
    uint8_t visited[FC_GENERATOR_PAGE]={0},path[FC_GENERATOR_PAGE];
    for (unsigned root=1;root<FC_GENERATOR_PAGE;++root) {
        if (visited[root] || (fc_get_u8(fc_effect_control(root,bank))&4)) continue;
        unsigned length=0;
        uint8_t id=root;
        while (id && visited[id]!=root) {
            uint32_t definition=fc_get_u32(PC_FX_DEFINITIONS+fc_effect_bank_offset(bank,id));
            if (!definition) break;
            visited[id]=root;
            path[length++]=id;
            if (persistent_effect(definition)) mark_persistent(bank,id);
            id=fc_get_u8(definition+PC_FX_DEF_SUCCESSOR);
        }
        if (visited[id]==root) {
            for (unsigned i=1;i<length;++i) mark_persistent(bank,path[i]);
            mark_persistent(bank,id);
        }
    }
}

/* Eligible actors queue in reverse order. Initialization may still change
   a band or disable its effect before the final lookup. */
static uint8_t actor_effect_id(uint32_t actor) {
    uint8_t band=fc_get_u8(actor+PC_ACTOR_BANDS);
    if (!band || (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS)) return 0;
    uint32_t entry=fc_get_u32(pc_impact_aggregate(band));
    return entry?fc_get_u8(entry):0;
}

void fc_start_actor_effect(uint32_t actor) {
    uint8_t id=actor_effect_id(actor);
    if (id) fc_request_effect(actor,id,NULL,fc_matches_player_impact(actor),0);
}

void fc_queue_actor_effect(uint32_t actor) {
    uint32_t pool=fc_get_u32(PC_FX_AGGREGATE_POOL);
    uint32_t phase=fc_get_u32(PC_PHASE);
    if (!pool || phase==FC_PHASE_PLAY || phase==FC_PHASE_BOARD) {
        fc_start_actor_effect(actor);
        return;
    }
    if (!actor_effect_id(actor)) return;
    uint32_t node=fc_pool_take(pool);
    if (!node) return;
    fc_set_u32(node+4,actor);
    fc_set_u32(node,fc_get_u32(PC_FX_AGGREGATE_QUEUE));
    fc_set_u32(PC_FX_AGGREGATE_QUEUE,node);
}

void fc_drain_actor_effects(void) {
    uint32_t node=fc_get_u32(PC_FX_AGGREGATE_QUEUE);
    for (unsigned bank=0;bank<FC_EFFECT_BANKS;++bank) classify_bank(bank);
    while (node) {
        fc_start_actor_effect(fc_get_u32(node+4));
        node=fc_get_u32(node);
    }
    fc_pool_free(fc_get_u32(PC_FX_AGGREGATE_POOL));
    fc_set_u32(PC_FX_AGGREGATE_POOL,0);
    fc_set_u32(PC_FX_AGGREGATE_QUEUE,0);
}

static void cancel_owner_effect(uint32_t effect,uint32_t actor,uint8_t id,
                                enum FcEffectCancelScope scope) {
    if (scope==FC_FX_CANCEL_BY_ID) {
        uint32_t definition=fc_get_u32(effect+PC_FX_DEFINITION);
        if (fc_get_u8(definition+PC_FX_DEF_ID)!=id) return;
    }
    uint32_t link=fc_get_u32(effect+PC_FX_ATTACHMENT);
    uint32_t owner=link && !fc_get_u8(link+PC_FX_LINK_KIND)?fc_get_u32(link+PC_FX_LINK_OWNER):0;
    if (owner!=actor) return;
    switch (fc_effect_cancel_action(scope,fc_get_u8(effect+PC_FX_MODE))) {
    case FC_FX_CANCEL_STOP: fc_stop_effect(effect); break;
    case FC_FX_CANCEL_MARK:
        fc_set_u8(effect+PC_FX_FLAGS,fc_get_u8(effect+PC_FX_FLAGS)|FC_FX_REMOVE);
        break;
    case FC_FX_CANCEL_KEEP: break;
    }
}

/* Stop handlers can change the next link. Pending births are separate
   from both the active lists and the camera-proximity queue. */
static void cancel_effects(uint32_t actor,uint8_t id,enum FcEffectCancelScope scope) {
    for (uint32_t slot=PC_FX_ACTIVE;slot<PC_FX_ACTIVE_END;slot+=4) {
        for (uint32_t effect=fc_get_u32(slot);effect;effect=fc_get_u32(effect+PC_FX_NEXT))
            cancel_owner_effect(effect,actor,id,scope);
    }
    uint32_t slot=PC_FX_PROXIMITY;
    for (uint32_t item=fc_get_u32(slot);item;) {
        uint32_t next=fc_get_u32(item+PC_FX_REQUEST_NEXT);
        if (fc_get_u32(item+PC_FX_REQUEST_OWNER)==actor &&
            (scope==FC_FX_CANCEL_BY_ACTOR || fc_get_u8(item+PC_FX_REQUEST_ID)==id)) {
            fc_set_u32(slot,next);
            fc_set_u32(item+PC_FX_REQUEST_NEXT,0);
            fc_pool_free(item);
        } else slot=item+PC_FX_REQUEST_NEXT;
        item=next;
    }
}

void fc_start_impact_effect(uint32_t actor) {
    fc_request_effect(actor,0xcd,NULL,1,0);
}

void fc_set_actor_effect(uint32_t actor,uint8_t id,int start) {
    if (start) fc_request_effect(actor,id,NULL,0,0);
    else cancel_effects(actor,id,FC_FX_CANCEL_BY_ID);
}

/* Finding an ID consumes the channel even when the subsequent request
   fails to allocate. Resolve the aggregate again for each selected bit. */
static int injury_channel(uint32_t actor,unsigned channel,enum FcInjuryColumn column) {
    uint8_t selector=fc_get_u8(actor+PC_IMPACT_SELECTOR);
    uint32_t table=fc_get_u32(pc_impact_aggregate(selector));
    if (!table) return 0;
    uint8_t id=fc_get_u8(table+pc_impact_channel(channel)+column);
    if (!id) return 0;
    fc_request_effect(actor,id,NULL,fc_matches_player_impact(actor),0);
    return 1;
}

void fc_publish_injury_effects(uint32_t actor,uint16_t channels) {
    cancel_effects(actor,0,FC_FX_CANCEL_BY_ACTOR);
    int maximum=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    int health=(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH);
    enum FcInjuryColumn column=fc_injury_column(fc_health_band(health,maximum).band);
    if (column==FC_INJURY_SKIP) return;
    fc_set_u8(PC_FX_INJURY_PUBLISH,1);
    int requested=0;
    for (unsigned i=0;i<FC_IMPACT_CHANNELS;++i) {
        if (channels&(1u<<i)) requested|=injury_channel(actor,i,column);
    }
    if (!requested) injury_channel(actor,0,column);
    fc_set_u8(PC_FX_INJURY_PUBLISH,0);
}
