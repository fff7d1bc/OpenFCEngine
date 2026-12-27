/* Weapon definitions are shared. Each player gets two amounts, a
   cooldown and a burst count for each of the three equipped weapons. */
#include "loadout.h"
#include "ammunition.h"
#include "rewrite_weapon_layout.h"
#include "rewrite_area_layout.h"
#include "rewrite_pulse_layout.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/actor_identity.h"
#include "rendering/effects/dome.h"
#include "rendering/effects/record_pool.h"
#include "resources/game_pool.h"
#include "resources/native_loadsvc.h"
#include "platform/records.h"
#include <stdio.h>

static void clear_endpoint(uint32_t point) {
    fc_set_u32(point+PC_ENDPOINT_DEADLINE,0);
    fc_set_u16(point+PC_ENDPOINT_ANGLE_Y,0);
    fc_set_u16(point+PC_ENDPOINT_ANGLE_X,0);
    fc_set_u8(point+PC_ENDPOINT_TURN,1);
    fc_set_u8(point+PC_ENDPOINT_FLAGS,0);
    fc_set_u32(point+PC_ENDPOINT_DX,0);
    fc_set_u32(point+PC_ENDPOINT_DY,0);
    fc_set_u32(point+PC_ENDPOINT_DZ,65536);
}

uint32_t fc_reserve_pulse(uint32_t owner,unsigned slot) {
    uint32_t cell=PC_PULSE_SLOTS;
    while (cell<PC_PULSE_SLOT_END && fc_get_u32(cell)) cell+=4;
    if (cell==PC_PULSE_SLOT_END) return 0;
    uint32_t state=fc_pool_alloc(PC_PULSE_BYTES,2);
    if (!state) return 0;
    int player=fc_get_u8(owner+PC_ACTOR_CLASS)==FC_CLASS_PLAYER,boost=0;
    if (player) {
        uint32_t data=fc_get_u32(owner+PC_ACTOR_PLAYER);
        boost=fc_ready_bank((int16_t)fc_get_u16(pc_ammo(data,slot,FC_AMMO_BOOST)));
    }
    uint32_t dome=player ? fc_create_dome(256,9) : fc_create_dome(512,13);
    if (!dome) {
        fc_pool_free(state);
        return 0;
    }
    fc_set_u32(state+PC_PULSE_DOME,dome);
    FcAreaPalette palette=fc_area_palette(player,boost);
    memcpy(fc_game_pointer(state+PC_PULSE_FLASH_COLOR),palette.boost,3);
    memcpy(fc_game_pointer(state+PC_PULSE_COLOR),palette.base,3);
    fc_set_u32(state+PC_PULSE_OWNER,owner);
    fc_set_u32(state+PC_PULSE_OWNER_ID,fc_get_u32(owner+PC_ACTOR_ID));
    fc_set_u16(state+PC_PULSE_FLAGS,0);
    fc_set_u32(state+PC_PULSE_DEADLINE,0);
    fc_set_u16(state+PC_PULSE_GOAL,2*fc_get_u16(owner+PC_AREA_ACTOR_RADIUS));
    fc_set_u16(state+PC_PULSE_RADIUS,0);
    fc_set_u16(state+PC_PULSE_VELOCITY,0);
    fc_set_u16(state+PC_PULSE_AMOUNT,0);
    fc_set_u32(state+PC_PULSE_NEXT_DRAIN,0);
    fc_set_u32(state+PC_PULSE_WEAPON_SLOT,slot);
    fc_set_u8(state+PC_PULSE_FLASH_DRAWS,0);
    for (unsigned i=0;i<PC_PULSE_ENDPOINT_COUNT;i++)
        clear_endpoint(state+PC_PULSE_ENDPOINTS+i*PC_ENDPOINT_BYTES);
    fc_set_u32(cell,state);
    return state;
}

void fc_release_pulse(uint32_t state) {
    fc_release_dome(fc_get_u32(state+PC_PULSE_DOME));
    fc_pool_free(state);
}

void fc_begin_area_weapons(void) {
    fc_set_u16(PC_AREA_LAST,UINT16_MAX);
    fc_create_record_pool(PC_AREA_POINTS,PC_AREA_POINT_BYTES,10);
    fc_create_record_pool(PC_AREA_CHAINS,PC_AREA_CHAIN_BYTES,10);
    for (uint32_t cell=PC_PULSE_SLOTS;cell<PC_PULSE_SLOT_END;cell+=4) fc_set_u32(cell,0);
    fc_set_u32(PC_AREA_PENDING_SOURCE,0);
}

void fc_end_area_weapons(void) {
    fc_release_record_pool(PC_AREA_POINTS);
    fc_release_record_pool(PC_AREA_CHAINS);
    for (uint32_t cell=PC_PULSE_SLOTS;cell<PC_PULSE_SLOT_END;cell+=4) {
        uint32_t state=fc_get_u32(cell);
        if (state) fc_release_pulse(state);
    }
}

/* Actor offsets can be reused between ticks. Drop a stale pointer while
   retaining the original identity alongside the rest of the effect. */
static void check_actor(uint32_t node,unsigned pointer,unsigned identity) {
    uint32_t actor=fc_get_u32(node+pointer);
    if (fc_actor_link(actor,node+identity)==FC_ACTOR_LINK_STALE)
        fc_set_u32(node+pointer,0);
}

static void sweep(uint32_t pool,unsigned marker) {
    uint32_t previous=0;
    for (uint32_t node=fc_get_u32(pool+PC_AREA_LIST_FIRST);node;) {
        uint32_t next=fc_get_u32(node+PC_AREA_NEXT);
        if (fc_get_u8(node+marker)&FC_AREA_RELEASE) {
            fc_return_record(pool,previous,node);
        } else {
            check_actor(node,PC_AREA_RECIPIENT,PC_AREA_RECIPIENT_ID);
            check_actor(node,PC_AREA_SOURCE,PC_AREA_SOURCE_ID);
            previous=node;
        }
        node=next;
    }
}

void fc_sweep_area_weapons(void) {
    sweep(PC_AREA_POINTS,PC_POINT_FLAGS);
    sweep(PC_AREA_CHAINS,PC_CHAIN_FLAGS);
}

int fc_load_player_ammo(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    unsigned side=fc_get_u8(player+PC_PLAYER_INDEX);
    unsigned option=fc_get_u32(pc_weapon_option(fc_get_u32(PC_SESSION),side));
    for (unsigned slot=0;slot<FC_WEAPON_SLOTS;slot++) {
        uint8_t id=fc_get_u8(pc_weapon_id(player,slot));
        uint32_t weapon=fc_weapon_definition(id);
        if (!weapon) {
            fprintf(stderr,"Cannot load player %u weapon %u (missing definition)\n",side+1,id);
            return 0;
        }
        uint32_t primary=pc_variant(weapon,FC_AMMO_PRIMARY);
        uint32_t boost=pc_variant(weapon,FC_AMMO_BOOST);
        int16_t base=(int16_t)fc_get_u16(primary+PC_VARIANT_START);
        int16_t bonus=(int16_t)fc_get_u16(boost+PC_VARIANT_START);
        fc_set_u16(pc_ammo(player,slot,FC_AMMO_PRIMARY),fc_supply_scale(base,option).scaled);
        fc_set_u16(pc_ammo(player,slot,FC_AMMO_BOOST),fc_supply_scale(bonus,option).scaled);
        fc_set_u8(pc_weapon_burst(player,slot),fc_get_u8(primary+PC_VARIANT_BURST));
        fc_set_u32(pc_weapon_cooldown(player,slot),0);
        if (fc_get_u8(primary+PC_VARIANT_FLAGS)&4) fc_set_u8(player+PC_WEAPON_LATCH,0);
        if (fc_get_u8(primary+PC_VARIANT_KIND)==13) fc_reserve_pulse(actor,slot);
    }
    fc_set_u32(player+PC_WEAPON_PENDING,0);
    fc_set_u32(player+PC_PLAYER_TARGET,0);
    fc_set_u32(player+PC_PLAYER_EXCLUDE,0);
    fc_set_u32(player+PC_PLAYER_TARGET_ID,UINT32_MAX);
    return 1;
}
