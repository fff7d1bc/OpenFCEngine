/* Each visit creates the tables in game order. Later resources and
   even the release passes can retain references to earlier allocations. */
#include "mission_data.h"
#include "descriptor_list.h"
#include "game_pool.h"
#include "game_stream.h"
#include "level_terrain.h"
#include "native_lifetime.h"
#include "platform/records.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "math/native_math.h"
#include "math/native_rng.h"
#include "math/native_vector.h"
#ifdef FC_DESKTOP_PLAYER
#include "core/play_session.h"
#endif

enum {
    FONT_COUNT=0x4a28c0,
    FRAGMENT_BASE=0x4a2900, FRAGMENT_HEAD=0x4a2904,
    FRAGMENT_COUNT=200, FRAGMENT_BYTES=88, FRAGMENT_NEXT=0x48,
    ROOT_TABLE=0x4a2b58, SPAWN_TABLE=0x4a2fbc,
    MODEL_FLAGS=0x511c04, MODEL_VERTICES=0x4a0f58, MODEL_AUX=0x4a074c
};

void fc_reset_level_catalogues(void) {
    fc_set_u32(PC_WEAPON_COUNT,0);
    fc_set_u32(PC_DESCRIPTOR_HEAD,0);
    fc_set_u32(PC_DESCRIPTOR_TAIL,0);
}

void fc_begin_level_math(void) {
    uint32_t table=fc_pool_alloc(2*FC_ROOT_COUNT,2);
    fc_set_u32(ROOT_TABLE,table);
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
    release_if_present(ROOT_TABLE);
}

void fc_reset_fire_configs(void) {
    fc_set_u32(PC_CADENCE_CONFIG_COUNT,0);
}

static void actor_palette(void) {
    static const uint32_t colours[31]={
        0x00f800,0xf8000000,0x00f80000,0xf8f80000,0x00f8f800,0xf800f800,0xf8f8f800,0x0078f800,
        0x007800,0x78000000,0x00780000,0x78780000,0x00787800,0x78007800,0x78787800,0x00387800,
        0x00f800,0xf8000000,0x00f80000,0x8080f800,0xf8807000,0x80f88000,0x0000f800,0xf8000000,
        0x00f80000,0xf8f80000,0x00f8f800,0xf800f800,0xf8f8f800,0x0078f800,0x78787800
    };
    static const uint32_t reset[]={0x4a2a9c,0x50e400,0x50e404,0x4a2914,PC_RPNS_BASE,0x50e420,0x50e380};
    for (unsigned i=0;i<sizeof reset/sizeof *reset;i++) fc_set_u32(reset[i],0);
    /* Preserve the order of the three colors written before palette reset. */
    fc_set_u32(0x50e384+4*2,colours[2]);
    fc_set_u32(0x50e384+4*18,colours[18]);
    fc_set_u32(0x50e384+4*24,colours[24]);
    fc_set_u32(0x4a2a98,0);
    for (unsigned i=0;i<31;i++)
        if (i!=2 && i!=18 && i!=24) fc_set_u32(0x50e384+4*i,colours[i]);
    fc_set_u8(0x4a2910,1);
    uint32_t session=fc_get_u32(PC_SESSION);
    uint32_t level=fc_get_u32(session+92)==1 ? 254 : fc_get_u32(session+12)==2 ? 300 : 200;
    fc_set_u32(0x50e424,level);
}

static void reset_rules(void) {
    fc_set_u32(PC_RULE_TABLE,0);
    fc_set_u32(PC_RULE_COUNT,0);
}

void fc_begin_level_data(void) {
    fc_set_u32(0x511f48,0);
    fc_set_u32(PC_VIEW_HEAD,0);
    fc_set_u32(PC_VIEW_SERIAL,0);
    actor_palette();
    fc_set_u32(0x511fc4,0);
    fc_set_u32(0x4a05a8,0);
    reset_rules();
    uint32_t table=fc_pool_alloc(0x204,2);
    fc_set_u32(SPAWN_TABLE,table);
    fc_set_u32(table,0);
    fc_set_u32(PC_GRAPH_COUNT,0);
    fc_set_u32(MODEL_FLAGS,fc_pool_alloc(1024,2));
    fc_set_u32(MODEL_VERTICES,fc_pool_alloc(2048,2));
    fc_set_u32(MODEL_AUX,fc_pool_alloc(256,2));
    fc_set_u16(0x4a0750,0);
    fc_begin_level_terrain();
}

static void begin_fragments(void) {
    fc_set_u32(0x50e8d8,0);
    uint32_t base=fc_pool_alloc(FRAGMENT_COUNT*FRAGMENT_BYTES,2);
    fc_set_u32(FRAGMENT_HEAD,base);
    fc_set_u32(FRAGMENT_BASE,base);
    if (!base) return;
    memset(fc_game_pointer(base),0,FRAGMENT_COUNT*FRAGMENT_BYTES);
    for (unsigned i=0;i<FRAGMENT_COUNT-1;i++) {
        uint32_t node=base+i*FRAGMENT_BYTES;
        fc_set_u32(node+FRAGMENT_NEXT,node+FRAGMENT_BYTES);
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
    fc_set_u32(0x4a2c04,0);
    fc_set_u32(0x50e2d8,0);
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
    release_if_present(0x4a2c04);
    fc_set_u32(0x4a2c04,0);
    release_if_present(0x50e2d8);
    fc_set_u32(0x50e2d8,0);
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
    fc_pool_free(fc_get_u32(MODEL_FLAGS));
    fc_pool_free(fc_get_u32(MODEL_VERTICES));
    fc_pool_free(fc_get_u32(MODEL_AUX));
    fc_end_level_terrain();
    for (uint32_t i=0;(int32_t)i<(int32_t)fc_get_u32(FONT_COUNT);i++)
        fc_pool_free(fc_get_u32(0x4a1ff0+i*0x11c));
    clear_chain(PC_VIEW_HEAD,PC_VIEW_NEXT);
}

void fc_end_level_data(void) {
    fc_set_u32(PC_WEAPON_COUNT,0);
    fc_pool_free(fc_get_u32(SPAWN_TABLE));
    fc_reset_fire_configs();
}

uint32_t fc_create_camera(void) {
    uint32_t camera=fc_pool_alloc(PC_VIEW_BYTES,2);
    memcpy(fc_game_pointer(camera+PC_VIEW_MATRIX),fc_game_pointer(0x48c158),48);
    memcpy(fc_game_pointer(camera+PC_VIEW_BASIS),fc_game_pointer(0x48c158),48);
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
