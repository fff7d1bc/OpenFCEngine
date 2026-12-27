/* Each visit owns both effect banks. Release notifications can still
   inspect every live bucket until the last owner has been visited. */
#include "rewrite_sprite_layout.h"
#include "effect_lifetime.h"
#include "effect_links.h"
#include "effect_callbacks.h"
#include "rewrite_effect_layout.h"
#include "record_pool.h"
#include "gameplay/weapons/loadout.h"
#include "platform/records.h"
#include "resources/game_pool.h"

void fc_begin_effects(void) {
    memset(fc_game_pointer(PC_FX_AGGREGATES),0,4*FC_GENERATOR_PAGE);
    memset(fc_game_pointer(PC_FX_DEFINITIONS),0,4*FC_EFFECT_SLOTS);
    /* Only the status byte is reset in each four-byte mode record. */
    for (unsigned i=0;i<FC_EFFECT_SLOTS;i++) fc_set_u8(PC_FX_MODES+4*i,0);
    fc_set_u8(PC_FX_INJURY_PUBLISH,0);
    fc_create_record_pool(PC_BOLT_POOL,72,10);
    fc_begin_area_weapons();
    fc_set_u32(PC_FX_AGGREGATE_POOL,fc_pool_create(256,8,1));
    fc_set_u32(PC_FX_AGGREGATE_QUEUE,0);
    memset(fc_game_pointer(PC_FX_ACTIVE),0,4*FC_GENERATOR_HEADS);
    fc_set_u32(PC_FX_NEWEST,0);
    fc_set_u32(PC_SPRITE_OWNERS,0);
}

static void release_owners(uint32_t owner) {
    while (owner) {
        uint32_t next=fc_get_u32(owner+PC_FX_NEXT);
        fc_effect_dispatch(fc_get_u32(owner+PC_FX_METHOD),
                           (FcEffectMessage){.method=FC_FX_METHOD_RELEASE,.owner=owner});
        owner=next;
    }
}

static void release_table(uint32_t table,unsigned count) {
    for (unsigned i=0;i<count;i++) {
        uint32_t entry=table+4*i;
        uint32_t record=fc_get_u32(entry);
        if (record) fc_pool_free(record);
        fc_set_u32(entry,0);
    }
}

void fc_end_effects(void) {
    for (unsigned i=0;i<FC_GENERATOR_HEADS;i++) release_owners(fc_get_u32(pc_fx_bucket(i)));
    memset(fc_game_pointer(PC_FX_ACTIVE),0,4*FC_GENERATOR_HEADS);
    release_owners(fc_get_u32(PC_FX_NEWEST));
    fc_set_u32(PC_FX_NEWEST,0);
    release_table(PC_FX_DEFINITIONS,FC_EFFECT_SLOTS);
    release_table(PC_FX_AGGREGATES,FC_GENERATOR_PAGE);
    uint32_t request=fc_get_u32(PC_FX_PROXIMITY);
    while (request) {
        uint32_t data=fc_get_u32(request+PC_FX_REQUEST_OVERRIDES);
        uint32_t next=fc_get_u32(request+PC_FX_REQUEST_NEXT);
        if (data) fc_pool_free(data);
        fc_pool_free(request);
        request=next;
    }
    fc_set_u32(PC_FX_PROXIMITY,0);
    fc_clear_effect_links();
    fc_release_record_pool(PC_BOLT_POOL);
    fc_end_area_weapons();
}
