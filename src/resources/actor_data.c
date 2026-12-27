/* Authored classes 87 through 99 install data used by live actors and
   the renderer. Their source descriptors are released after setup. */
#include "actor_data.h"
#include "effect_catalogue.h"
#include "game_pool.h"
#include "native_lifetime.h"
#include "native_loadsvc.h"
#include "descriptor_list.h"
#include "platform/records.h"
#include "gameplay/actors/rewrite_schedsvc.h"
#include "gameplay/actors/rewrite_props.h"
#include "gameplay/missions/native_region.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "rendering/effects/sprites.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "math/native_rng.h"
#include <stdio.h>

static int fc_load_visual_effect(const FcActorResource *actor) {
    return actor->bytes>=88 && fc_register_effect(actor->definition,88,actor->bank);
}

static int fc_load_strand_or_pieces_effect(const FcActorResource *actor) {
    return actor->bytes>=76 && fc_register_effect(actor->definition,76,actor->bank);
}

static int fc_load_effect_aggregate(const FcActorResource *actor) {
    return actor->bytes>=48 && fc_register_aggregate(actor->definition);
}

static int fc_load_ring_effect(const FcActorResource *actor) {
    return actor->bytes>=84 && fc_register_effect(actor->definition,84,actor->bank);
}

static int fc_load_cloud_effect(const FcActorResource *actor) {
    return actor->bytes>=96 && fc_register_effect(actor->definition,96,actor->bank);
}

static int fc_load_mission_region(const FcActorResource *actor) {
    uint32_t data=actor->definition;
    if (actor->bytes<PC_REGION_DATA_FILTER+2) return 0;
    uint32_t region=fc_pool_alloc(PC_REGION_BYTES,3);
    if (!region) return 0;
    fc_set_u32(region+PC_REGION_NEXT,fc_get_u32(PC_REGION_HEAD));
    fc_set_u32(PC_REGION_HEAD,region);
    fc_set_u32(region+PC_REGION_SCRIPT,fc_get_u32(actor->item+PC_REGION_DESCRIPTOR_SCRIPT));
    fc_set_u32(region+PC_REGION_ID,fc_get_u32(data+PC_REGION_DATA_ID));
    uint32_t point[3];
    memcpy(point,fc_game_pointer(data+PC_REGION_DATA_X),sizeof point);
    fc_set_u16(region+PC_REGION_X,point[0]>>8);
    fc_set_u16(region+PC_REGION_Z,point[2]>>8);
    int8_t selector=(int8_t)fc_get_u8(data+PC_REGION_LAYER);
    uint32_t floor=fc_ranked_floor(point,(int32_t)fc_region_layer(selector));
    fc_set_u16(region+PC_REGION_Y,floor>>8);
    int16_t x=(int16_t)fc_get_u16(data+PC_REGION_LENGTH_X);
    int16_t y=(int16_t)fc_get_u16(data+PC_REGION_LENGTH_Y);
    int16_t z=(int16_t)fc_get_u16(data+PC_REGION_LENGTH_Z);
    fc_set_u16(region+PC_REGION_HALF_X,fc_region_half_extent(x));
    fc_set_u16(region+PC_REGION_HALF_Y,fc_region_half_extent(y));
    fc_set_u16(region+PC_REGION_HALF_Z,fc_region_half_extent(z));
    fc_set_u16(region+PC_REGION_FILTER,fc_get_u16(data+PC_REGION_DATA_FILTER));
    fc_set_u8(region+PC_REGION_FLAGS,fc_get_u8(data+PC_REGION_DATA_FLAGS));
    fc_set_u32(region+PC_REGION_ACTOR,0);
    fc_set_u32(region+PC_REGION_ACTOR_ID,UINT32_MAX);
    fc_set_u8(region+PC_REGION_PENDING,0);
    fc_set_u16(region+PC_REGION_DELAY,fc_random_primary()&255);
    return 1;
}

static int fc_load_mission_prop(const FcActorResource *actor) {
    if (actor->bytes<36 || !actor->count) return 0;
    uint32_t table=actor->references;
    uint32_t item=fc_find_descriptor(fc_get_u32(table+4),fc_get_u32(table+8));
    if (!item || !fc_get_u32(item)) return 0;
    fc_set_u32(table,actor->count);
    fc_set_u32(table+8,item);
    fc_create_prop(fc_game_pointer(actor->definition),fc_get_u32(item),UINT32_MAX,0);
    return 1;
}

static int fc_load_permanent_sprite(const FcActorResource *actor) {
    if (actor->bytes<=PC_SPRITE_TEMPLATE_BLUE) return 0;
    int8_t type=(int8_t)fc_get_u8(actor->definition+PC_SPRITE_TEMPLATE_TYPE);
    if (type<0 && actor->bytes<PC_SPRITE_TEMPLATE_INTERVAL+2) return 0;
    fc_insert_permanent_sprite(actor->definition);
    return 1;
}

static void scale_fire(uint32_t data,unsigned first,unsigned second) {
    int16_t speed=(int16_t)fc_get_u16(data+PC_SHOT_PREDICTION_RATE);
    int16_t acceleration=(int16_t)fc_get_u16(data+PC_SHOT_ACCELERATION);
    int16_t lifetime=(int16_t)fc_get_u16(data+PC_SHOT_MINE_LIFETIME);
    fc_set_u16(data+PC_SHOT_PREDICTION_RATE,fc_definition_speed(speed));
    fc_set_u16(data+PC_SHOT_ACCELERATION,fc_definition_acceleration(acceleration));
    fc_set_u16(data+PC_SHOT_MINE_LIFETIME,fc_definition_ticks(lifetime));
    fc_set_u16(data+first,fc_definition_ticks((int16_t)fc_get_u16(data+first)));
    fc_set_u16(data+second,fc_definition_ticks((int16_t)fc_get_u16(data+second)));
}

static void resolve_four(uint32_t destination,uint32_t references) {
    for (unsigned i=0;i<4;i++) {
        uint32_t link=references+4+8*i;
        uint32_t key=fc_get_u32(link+4);
        fc_set_u32(destination+4*i,key ? fc_find_descriptor(fc_get_u32(link),key) : 0);
    }
}

static int fc_load_actor_fire_config(const FcActorResource *actor) {
    uint32_t count=fc_get_u32(PC_CADENCE_CONFIG_COUNT);
    if (count>=(PC_CADENCE_CONFIG_COUNT-PC_CADENCE_CONFIGS)/PC_FIRE_CONFIG_BYTES ||
        actor->bytes<20+PC_FIRE_DESCRIPTORS || actor->count<4) return 0;
    uint32_t row=pc_fire_config(count);
    fc_set_u32(PC_CADENCE_CONFIG_COUNT,count+1);
    memcpy(fc_game_pointer(row),fc_game_pointer(actor->definition+20),PC_FIRE_DESCRIPTORS);
    scale_fire(row,PC_FIRE_REST_TICKS,PC_FIRE_SHOT_TICKS);
    resolve_four(row+PC_FIRE_DESCRIPTORS,actor->references);
    return 1;
}

static int fc_load_player_weapon(const FcActorResource *actor) {
    uint32_t count=fc_get_u32(PC_WEAPON_COUNT);
    /* Mission files can contain more entries than the six active rows. */
    if (count>=PC_WEAPON_LIMIT) return 1;
    if (actor->bytes<20+PC_WEAPON_DESCRIPTOR_A || actor->count<4) return 0;
    uint32_t row=pc_weapon_definition(count);
    fc_set_u32(PC_WEAPON_COUNT,count+1);
    memcpy(fc_game_pointer(row),fc_game_pointer(actor->definition+20),PC_WEAPON_DESCRIPTOR_A);
    scale_fire(pc_variant(row,FC_AMMO_PRIMARY),PC_VARIANT_INTERVAL,PC_VARIANT_RELOAD);
    scale_fire(pc_variant(row,FC_AMMO_BOOST),PC_VARIANT_INTERVAL,PC_VARIANT_RELOAD);
    resolve_four(row+PC_WEAPON_DESCRIPTOR_A,actor->references);
    return 1;
}

#define REGISTER(class_id,loader) [class_id-FC_CACT_SETUP_FIRST]=loader,
static int (*const loaders[FC_CACT_SETUP_COUNT])(const FcActorResource *)={
    FC_CACT_LOADERS(REGISTER)
};
#undef REGISTER

int fc_load_actor_data(const FcActorResource *actor,unsigned index) {
    if (index>=FC_CACT_SETUP_COUNT || !loaders[index](actor))
        return fc_reject_actor_resource(actor->item,
            index==96-FC_CACT_SETUP_FIRST ? "invalid prop or missing model" : "invalid setup data");
    fc_pool_free(actor->item);
    return 1;
}

/* Csfx entries use the same definition format as tACT. Class 86 is a
   bank selection scoped to the batch. No setup handler retains its input. */
int fc_load_effect_batch(uint32_t item) {
    uint32_t data=fc_get_u32(item),bytes=fc_get_u32(item+32);
    FcActorResource actor={.item=item};
    if (!fc_game_readable(data,bytes)) goto reject;
    for (uint32_t pos=0;pos<bytes;) {
        if (bytes-pos<13) goto reject;
        uint32_t entry=data+pos;
        uint32_t length=fc_get_u32(entry+4);
        if (length<13 || length>bytes-pos) goto reject;
        pos+=length;
        actor.definition=entry+8;
        actor.bytes=length-8;
        unsigned kind=fc_get_u8(actor.definition+4);
        if (kind==86) {
            if (actor.bytes<24) goto reject;
            actor.bank=fc_get_u32(actor.definition+20);
            if (actor.bank>=FC_EFFECT_BANKS) goto reject;
        } else {
            if (kind<FC_CACT_SETUP_FIRST || kind>FC_EFFECT_CLOUD) goto reject;
            if (!loaders[fc_cact_setup_index(kind)](&actor)) goto reject;
        }
    }
    fc_pool_free(item);
    return 1;
reject:
    fprintf(stderr,"Cannot load mission effect batch %u (invalid definition)\n",fc_get_u32(item+PC_RESOURCE_ID));
    fc_pool_free(item);
    return 0;
}
