/* Each visit creates the tables in game order. Later resources and
   even the release passes can retain references to earlier allocations. */
#include "rendering/effects/rewrite_effect_layout.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "rendering/effects/native_generation.h"
#include "rendering/hud/hud.h"
#include "mission_data.h"
#include "descriptor_list.h"
#include "game_pool.h"
#include "game_stream.h"
#include "level_terrain.h"
#include "native_lifetime.h"
#include "platform/records.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/active_roster.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/scripts/rewrite_message_layout.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/models/rewrite_modelsvc_material.h"
#include "rendering/view/rewrite_view_layout.h"
#include "math/native_math.h"
#include "math/native_rng.h"
#include "math/native_vector.h"
#include "math/normal_table.h"
#ifdef FC_DESKTOP_PLAYER
#include "core/play_session.h"
#endif

void fc_reset_level_catalogues(void) {
    fc_set_u32(PC_WEAPON_COUNT,0);
    fc_set_u32(PC_DESCRIPTOR_HEAD,0);
    fc_set_u32(PC_DESCRIPTOR_TAIL,0);
}

void fc_begin_level_math(void) {
    uint32_t table=fc_pool_alloc(2*FC_ROOT_COUNT,2);
    fc_set_u32(PC_NORM_TABLE,table);
    for (unsigned i=0;i<FC_ROOT_COUNT;i++) {
        uint32_t root=fc_root_q16(fc_reciprocal(i));
        int scale=(int)fc_bit_index(root)-10;
        fc_set_u16(table+2*i,fc_norm_table_entry(root,scale));
    }
    /* The fixed seed precedes the mission seed in the tape. */
#ifdef FC_DESKTOP_PLAYER
    fc_random_seed(fc_session_seed(1111));
#else
    fc_random_seed(1111);
#endif
}

static void release_if_present(uint32_t field) {
    uint32_t address=fc_get_u32(field);
    if (address) fc_pool_free(address);
}

void fc_end_level_math(void) {
    release_if_present(PC_NORM_TABLE);
}

void fc_reset_fire_configs(void) {
    fc_set_u32(PC_CADENCE_CONFIG_COUNT,0);
}

static void actor_palette(void) {
    /* The authored list starts at entry one. */
    const uint32_t first=pc_actor_colour_slot(1);
    static const uint32_t colours[PC_ACTOR_COLOUR_COUNT-1]={
        0x00f800,0xf8000000,0x00f80000,0xf8f80000,0x00f8f800,0xf800f800,0xf8f8f800,0x0078f800,
        0x007800,0x78000000,0x00780000,0x78780000,0x00787800,0x78007800,0x78787800,0x00387800,
        0x00f800,0xf8000000,0x00f80000,0x8080f800,0xf8807000,0x80f88000,0x0000f800,0xf8000000,
        0x00f80000,0xf8f80000,0x00f8f800,0xf800f800,0xf8f8f800,0x0078f800,0x78787800
    };
    static const uint32_t reset[]={
        PC_SELECTION_DEADLINE,PC_ACTOR_HEAD,PC_ACTOR_TAIL,PC_ACTOR_SERIAL,
        PC_RPNS_BASE,PC_ACTIVE_COUNT,PC_ACTOR_PALETTE
    };
    for (unsigned i=0;i<sizeof reset/sizeof *reset;i++) fc_set_u32(reset[i],0);
    /* Preserve the order of the three colors written before palette reset. */
    fc_set_u32(first+4*2,colours[2]);
    fc_set_u32(first+4*18,colours[18]);
    fc_set_u32(first+4*24,colours[24]);
    fc_set_u32(PC_RETRY_MASK,0);
    for (unsigned i=0;i<PC_ACTOR_COLOUR_COUNT-1;i++)
        if (i!=2 && i!=18 && i!=24) fc_set_u32(first+4*i,colours[i]);
    fc_set_u8(PC_FLIGHT_FIELD_PENDING,1);
    uint32_t session=fc_get_u32(PC_SESSION);
    uint32_t limit=fc_get_u32(session+PC_SESSION_MODE)==FC_SESSION_ASSAULT ? FC_SELECTION_PAIRED :
                   fc_get_u32(session+PC_SESSION_PLAYERS)==2 ? FC_SELECTION_EXTENDED : FC_SELECTION_NORMAL;
    fc_set_u32(PC_ACTIVE_LIMIT,limit);
}

static void reset_rules(void) {
    fc_set_u32(PC_RULE_TABLE,0);
    fc_set_u32(PC_RULE_COUNT,0);
}

void fc_begin_level_data(void) {
    fc_set_u32(PC_VIEW,0);
    fc_set_u32(PC_VIEW_HEAD,0);
    fc_set_u32(PC_VIEW_SERIAL,0);
    actor_palette();
    fc_set_u32(0x511fc4,0);
    fc_set_u32(0x4a05a8,0);
    reset_rules();
    uint32_t table=fc_pool_alloc(0x204,2);
    fc_set_u32(PC_ORDER_TABLE,table);
    fc_set_u32(table,0);
    fc_set_u32(PC_GRAPH_COUNT,0);
    fc_set_u32(PC_DOME_MASK_BUFFER,fc_pool_alloc(PC_DOME_MASK_BYTES,2));
    fc_set_u32(MODEL_POINTS,fc_pool_alloc(2048,2));
    fc_set_u32(MODEL_CLIP,fc_pool_alloc(256,2));
    fc_set_u16(FC_MODEL_UV_SHIFT,0);
    fc_begin_level_terrain();
}

static void begin_fragments(void) {
    fc_set_u32(FRAGMENT_COUNT,0);
    uint32_t base=fc_pool_alloc(FC_FRAGMENT_CAPACITY*FRAGMENT_BYTES,2);
    fc_set_u32(FRAGMENT_FREE,base);
    fc_set_u32(FRAGMENT_BASE,base);
    if (!base) return;
    memset(fc_game_pointer(base),0,FC_FRAGMENT_CAPACITY*FRAGMENT_BYTES);
    for (unsigned i=0;i<FC_FRAGMENT_CAPACITY-1;i++) {
        uint32_t node=base+i*FRAGMENT_BYTES;
        fc_set_u32(node+PART_NEXT,node+FRAGMENT_BYTES);
    }
}

void fc_begin_level_entities(void) {
    fc_set_u32(PC_SPRITE_LAST_GC,0);
    fc_set_u32(PC_SPRITE_TYPE_COUNT,0);
    fc_set_u32(PC_SPRITE_BITMAPS,0);
    fc_set_u32(PC_SPRITE_GRID,0);
    uint32_t sprites=fc_pool_create(PC_SPRITE_CAPACITY,PC_SPRITE_BYTES,2);
    fc_set_u32(PC_SPRITE_ANIMATIONS,0);
    fc_set_u32(PC_SPRITE_POOL,sprites);
    fc_set_u32(PC_PYR_DEFINITIONS,0);
    fc_set_u32(PC_PYR_PALETTES,0);
    fc_set_u32(PC_PYR_PAGE,0);
    fc_set_u32(0x4a1404,0);
    fc_set_u32(PC_PROP_GRID,0);
    fc_set_u32(PC_PROP_POOL,fc_pool_create(250,PC_PROP_BYTES,2));
    uint32_t audio=fc_pool_alloc(260,2);
    fc_set_u32(PC_PROP_AUDIO,audio);
    fc_set_u32(audio,UINT32_MAX);
    fc_set_u32(PC_REGION_HEAD,0);
    begin_fragments();
}

void fc_release_fragments(void) {
    fc_pool_free(fc_get_u32(FRAGMENT_BASE));
    fc_set_u32(FRAGMENT_BASE,0);
}

void fc_release_pyramid(void) {
    uint32_t table=fc_get_u32(PC_PYR_DEFINITIONS);
    if (table) {
        uint32_t count=fc_get_u32(PC_PYR_COUNT);
        while ((int32_t)count>0) fc_pool_free(fc_get_u32(table+4*--count));
        fc_pool_free(table);
        fc_set_u32(PC_PYR_DEFINITIONS,0);
    }
    fc_set_u32(PC_PYR_COUNT,0);
    release_if_present(PC_PYR_PALETTES);
    fc_set_u32(PC_PYR_PALETTES,0);
    release_if_present(PC_PYR_PAGE);
    fc_set_u32(PC_PYR_PAGE,0);
}

static void clear_chain(uint32_t head,unsigned link) {
    uint32_t node=fc_get_u32(head);
    while (node) {
        uint32_t next=fc_get_u32(node+link);
        fc_pool_free(node);
        node=next;
    }
    fc_set_u32(head,0);
}

void fc_end_level_entities(void) {
    reset_rules();
    fc_release_pyramid();
    release_if_present(PC_SPRITE_ANIMATIONS);
    fc_set_u32(PC_SPRITE_ANIMATIONS,0);
    fc_pool_free(fc_get_u32(PC_SPRITE_POOL));
    fc_set_u32(PC_SPRITE_POOL,0);
    release_if_present(PC_SPRITE_GRID);
    fc_set_u32(PC_SPRITE_GRID,0);
    fc_pool_free(fc_get_u32(PC_PROP_POOL));
    fc_set_u32(PC_PROP_POOL,0);
    release_if_present(PC_PROP_GRID);
    fc_set_u32(PC_PROP_GRID,0);
    release_if_present(PC_PROP_AUDIO);
    clear_chain(PC_REGION_HEAD,PC_REGION_NEXT);
    fc_pool_free(fc_get_u32(PC_DOME_MASK_BUFFER));
    fc_pool_free(fc_get_u32(MODEL_POINTS));
    fc_pool_free(fc_get_u32(MODEL_CLIP));
    fc_end_level_terrain();
    for (uint32_t i=0;(int32_t)i<(int32_t)fc_get_u32(PC_HUD_FONT_COUNT);i++)
        fc_pool_free(fc_get_u32(pc_hud_font(i)+PC_HUD_FONT_SOURCE));
    clear_chain(PC_VIEW_HEAD,PC_VIEW_NEXT);
}

void fc_end_level_data(void) {
    fc_set_u32(PC_WEAPON_COUNT,0);
    fc_pool_free(fc_get_u32(PC_ORDER_TABLE));
    fc_reset_fire_configs();
}

uint32_t fc_create_camera(void) {
    uint32_t camera=fc_pool_alloc(PC_VIEW_BYTES,2);
    memcpy(fc_game_pointer(camera+PC_VIEW_MATRIX),fc_game_pointer(PC_MODEL_IDENTITY),PC_MATRIX_BYTES);
    memcpy(fc_game_pointer(camera+PC_VIEW_BASIS),fc_game_pointer(PC_MODEL_IDENTITY),PC_MATRIX_BYTES);
    uint32_t serial=fc_get_u32(PC_VIEW_SERIAL);
    fc_set_u32(camera+PC_VIEW_ID,serial);
    fc_set_u32(PC_VIEW_SERIAL,serial+1);
    fc_set_u32(camera+PC_VIEW_NEXT,0);
    uint32_t last=fc_get_u32(PC_VIEW_HEAD);
    if (last) {
        while (fc_get_u32(last+PC_VIEW_NEXT)) last=fc_get_u32(last+PC_VIEW_NEXT);
        fc_set_u32(last+PC_VIEW_NEXT,camera);
    } else fc_set_u32(PC_VIEW_HEAD,camera);
    fc_set_u32(camera+PC_VIEW_PREVIOUS,last);
    return serial;
}

void fc_load_stream_index(uint32_t resource) {
    fc_add_descriptor(resource);
    uint32_t data=fc_get_u32(resource),bytes=fc_get_u32(resource+32);
    fc_stream_set_resources(fc_chunk_body(data,bytes,0x74544f53,fc_get_u32(resource+28)));
}

void fc_load_level_rules(uint32_t resource) {
    fc_add_descriptor(resource);
    uint32_t data=fc_get_u32(resource),bytes=fc_get_u32(resource+32),id=fc_get_u32(resource+28);
    uint32_t header=fc_chunk_header(data,bytes,0x7446554e,id);
    uint32_t programs=fc_chunk_body(data,bytes,0x74455854,id);
    uint32_t count=(fc_get_u32(header+PC_CHUNK_SPAN)-PC_CHUNK_HEADER_BYTES)/PC_RULE_BYTES;
    uint32_t table=header+PC_CHUNK_HEADER_BYTES;
    fc_set_u32(PC_RULE_COUNT,count);
    fc_set_u32(PC_RULE_TABLE,table);
    for (unsigned i=0;i<count;i++) {
        uint32_t period=pc_rule_field(table,i,FC_PERIOD);
        FcRuleStart start=fc_rule_start(fc_get_u32(period));
        fc_set_u32(period,start.period);
        uint32_t delay=start.period;
        if (start.take_draw) {
            uint32_t draw=fc_random_primary();
            uint32_t interval=fc_get_u32(period);
            delay=interval ? draw%interval : 0;
        }
        fc_set_u32(pc_rule_field(table,i,FC_COUNTDOWN),delay);
        uint32_t condition=pc_rule_field(table,i,FC_CONDITION);
        uint32_t action=pc_rule_field(table,i,FC_ACTION_PROGRAM);
        fc_set_u32(condition,fc_get_u32(condition)+programs);
        fc_set_u32(action,fc_get_u32(action)+programs);
    }
}
