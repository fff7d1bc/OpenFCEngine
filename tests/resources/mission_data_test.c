/* Exercise a complete visit with synthetic GRDB, tFUN, tEXT and tTOS
   chunks. All records live in the regular mission allocator. */
#include "active_slots.h"
#include "record_setup.h"
#define fc_create_camera real_create_camera
#include "mission_data.h"
#include "resources/level_terrain.h"
#include "resources/descriptor_list.h"
#include "mission_pool.h"
#include "resources/game_stream.h"
#include "platform/records.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "random_check.h"
#include <assert.h>

void fc_build_flight_field(void);
static uint32_t stream_table;
void fc_stream_set_resources(uint32_t table) { stream_table=table; }

static uint32_t descriptor(uint32_t bytes) {
    uint32_t block=fc_pool_alloc(48+bytes,2);
    memset(fc_game_pointer(block),0,48+bytes);
    fc_set_u32(block,block+48);
    fc_set_u32(block+28,7);
    fc_set_u32(block+32,bytes);
    return block;
}

static void chunk(uint32_t address,uint32_t tag,uint32_t bytes) {
    fc_set_u32(address,tag);
    fc_set_u32(address+4,bytes);
    fc_set_u32(address+8,7);
}

static void scripts(void) {
    uint32_t audio=descriptor(20);
    chunk(audio+48,0x74544f53,20);
    fc_load_stream_index(audio);
    assert(stream_table==audio+60);
    uint32_t rules=descriptor(72+76),table=rules+60,programs=rules+132;
    chunk(rules+48,0x7446554e,72);
    chunk(rules+120,0x74455854,76);
    for (unsigned i=0;i<3;i++) {
        uint32_t row=table+20*i;
        fc_set_u32(row,4);
        fc_set_u32(row+4,i-1);
        fc_set_u32(row+8,UINT32_MAX);
        fc_set_u32(row+12,40+2*i);
        fc_set_u32(row+16,41+2*i);
    }
    FcRandomState expected=fc_random_snapshot();
    fc_draw(&expected.stream[0]); /* Even the zero period consumes a draw. */
    unsigned delay=fc_draw(&expected.stream[0]).value%5;
    fc_load_level_rules(rules);
    assert(random_matches(&expected));
    assert(fc_get_u32(PC_RULE_TABLE)==table && fc_get_u32(PC_RULE_COUNT)==3);
    assert(fc_get_u32(table+4)==5 && fc_get_u32(table+8)==5);
    assert(fc_get_u32(table+24)==0 && fc_get_u32(table+28)==0);
    assert(fc_get_u32(table+44)==5 && fc_get_u32(table+48)==delay);
    for (unsigned i=0;i<3;i++) {
        uint32_t row=table+20*i;
        assert(fc_get_u32(row)==4);
        assert(fc_get_u32(row+12)==programs+40+2*i);
        assert(fc_get_u32(row+16)==programs+41+2*i);
    }
    assert(fc_get_u32(PC_DESCRIPTOR_HEAD)==audio && fc_get_u32(PC_DESCRIPTOR_TAIL)==rules);

    /* A broken tEXT span cannot supply a program base. Publishing no
       rules also keeps their random countdowns out of the stream. */
    uint32_t malformed=descriptor(44);
    chunk(malformed+48,0x7446554e,32);
    chunk(malformed+80,0x74455854,0);
    fc_load_level_rules(malformed);
    assert(!fc_get_u32(PC_RULE_TABLE) && !fc_get_u32(PC_RULE_COUNT));
    assert(random_matches(&expected));
}

static void terrain(uint32_t z,uint32_t x) {
    enum { WIDTH=14, HEIGHT=16, SPAN=12+36+4*WIDTH*HEIGHT };
    uint32_t record=descriptor(12+SPAN);
    chunk(record+48,0x47524442,12);
    chunk(record+60,0x47524442,SPAN);
    uint32_t grid=record+72;
    fc_set_u32(grid+4,WIDTH);
    fc_set_u32(grid+8,HEIGHT);
    fc_set_u32(grid+12,z);
    fc_set_u32(grid+16,x);
    fc_set_u32(grid+24,4);
    assert(fc_load_level_grid(record));
    /* Malformed replacement records are released. The current grid and
       its indices survive, and teardown must still coalesce the pool. */
    uint32_t bad=descriptor(12);
    chunk(bad+48,0x47524442,0);
    assert(!fc_load_level_grid(bad));
    assert(fc_get_u32(PC_TERRAIN_GRID)==grid);
    assert(fc_get_u32(0x4a3038)==52 && fc_get_u32(0x4a303c)==60);
    assert(fc_get_u32(0x4a31b0) && fc_get_u32(fc_get_u32(0x4a31b0)-4)>=52*60);
    assert(fc_get_u32(grid+12)==0u-x && !fc_get_u32(grid+16) && fc_get_u32(grid+20)==0u-z);
    assert(fc_get_u32(0x4a3ae8)==0x80000+z && fc_get_u32(0x4a3aec)==0x120000+z);
    assert(fc_get_u32(0x4a3af0)==0x80000+x && fc_get_u32(0x4a3af4)==0x160000+z);
    assert(fc_get_u32(0x4a3af8)==353862 && fc_get_u32(0x4a3afc)==(x ? 294894u : 252774u));
    assert(fc_get_u32(PC_PROP_ROWS)==15 && fc_get_u32(PC_PROP_COLUMNS)==13);
    assert(fc_get_u32(PC_SPRITE_ROWS)==15 && fc_get_u32(PC_SPRITE_STRIDE)==13);
    for (unsigned i=0;i<13*15;i++) {
        assert(fc_get_u32(fc_get_u32(PC_SPRITE_GRID)+4*i)==0);
        assert(fc_get_u32(fc_get_u32(PC_PROP_GRID)+8*i)==0);
        assert(fc_get_u32(fc_get_u32(PC_PROP_GRID)+8*i+4)==0);
    }
    /* Raised sections at opposite corners expose edge clamping and the
       transition from positive elevations to negative neighbours. */
    uint32_t sections=fc_get_u32(PC_TERRAIN_SECTIONS);
    fc_set_u32(sections,TEST_RECORD(0x10000));
    fc_set_u32(sections+4,TEST_RECORD(0x10400));
    memset(fc_game_pointer(TEST_RECORD(0x10000)),0xf0,1024);
    memset(fc_game_pointer(TEST_RECORD(0x10400)),24,1024);
    fc_set_u32(grid+36+4*(3*WIDTH+3),0x80000007);
    fc_set_u32(grid+36+4*(11*WIDTH+9),4);
    fc_build_flight_field();
    uint32_t field=fc_get_u32(0x4a3ae4);
    assert(fc_get_u32(0x4a3adc)==56 && fc_get_u32(0x4a3ae0)==70);
    assert(fc_get_u32(0x4a3ad8)==0x62000);
    assert(fc_get_u8(field)==24 && fc_get_u8(field+72*56-1)==24);
    assert((int8_t)fc_get_u8(field+8)==-6 && (int8_t)fc_get_u8(field+8*56)==-6);
    assert((int8_t)fc_get_u8(field+8*56+8)==-13 && (int8_t)fc_get_u8(field+9*56+9)==-16);
}

static void entities(void) {
    assert(fc_get_u32(fc_get_u32(PC_PROP_AUDIO))==UINT32_MAX);
    uint32_t fragment=fc_get_u32(0x4a2904);
    for (unsigned i=0;i<200;i++) {
        assert(fragment==fc_get_u32(0x4a2900)+88*i);
        fragment=fc_get_u32(fragment+0x48);
    }
    assert(fragment==0);
    for (unsigned i=0;i<48;i++) fc_set_u8(0x48c158+i,i+1);
    assert(fc_create_camera()==0);
    assert(fc_create_camera()==1);
    uint32_t first=fc_get_u32(0x4a1d44),second=fc_get_u32(first+0x8c);
    assert(second && fc_get_u32(second+0x90)==first && !fc_get_u32(second+0x8c));
    assert(!memcmp(fc_game_pointer(first+0x28),fc_game_pointer(0x48c158),48));
    assert(!memcmp(fc_game_pointer(second+0x58),fc_game_pointer(0x48c158),48));

    uint32_t pyramid=fc_pool_alloc(8,2);
    for (unsigned i=0;i<2;i++) fc_set_u32(pyramid+4*i,fc_pool_alloc(32,2));
    fc_set_u32(PC_PYR_DEFINITIONS,pyramid);
    fc_set_u32(PC_PYR_COUNT,2);
    fc_set_u32(0x4a2c04,fc_pool_alloc(32,2));
    fc_set_u32(0x50e2d8,fc_pool_alloc(32,2));
    /* Fill every slot. The final pool check catches a missed release.
       Keep the resource displacement and stride independent of the reader. */
    fc_set_u32(0x4a28c0,8);
    for (unsigned i=0;i<8;i++) fc_set_u32(0x4a1ff0+284*i,fc_pool_alloc(128,2));
    uint32_t region=fc_pool_alloc(256,2);
    fc_set_u32(PC_REGION_HEAD,region);
    fc_set_u32(region+PC_REGION_NEXT,0);
}

static void visit(unsigned mode) {
    fc_arena_reset();
    uint32_t first=fc_pool_alloc(4,2);
    fc_pool_free(first);
    fc_set_u32(PC_SESSION,TEST_RECORD(0xf000));
    fc_set_u32(TEST_RECORD(0xf000)+92,mode==1);
    fc_set_u32(TEST_RECORD(0xf000)+12,mode);
    fc_set_u32(PC_GRAPH_COUNT,7);
    fc_set_u32(PC_WEAPON_COUNT,9);
    fc_set_u32(PC_CADENCE_CONFIG_COUNT,11);
    fc_reset_level_catalogues();
    fc_begin_level_math();
    fc_reset_fire_configs();
    fc_set_u32(0x4a2910,0x76543200);
    memset(fc_game_pointer(0x4a3b08),0x6d,514);
    memset(fc_game_pointer(0x50e380),0x6d,128);
    fc_begin_level_data();
    assert(fc_get_u32(0x4a2910)==0x76543201);
    assert(!fc_get_u32(PC_GRAPH_COUNT) && !fc_get_u32(PC_WEAPON_COUNT));
    assert(!fc_get_u32(PC_CADENCE_CONFIG_COUNT));
    assert(fc_test_active_limit()==(mode==1 ? 254u : mode==2 ? 300u : 200u));
    /* Model loading borrows four consecutive banks from the terrain
       points. Their pointer fields occur in a different order. */
    uint32_t points=fc_get_u32(PC_TERRAIN_POINTS);
    assert(points && fc_get_u32(0x4a0574)==points && fc_get_u32(0x4a059c)==points+1024);
    assert(fc_get_u32(0x4a0594)==points+2048 && fc_get_u32(0x4a058c)==points+3072);
    uint32_t masks=fc_get_u32(0x511c04);
    assert(masks && masks!=points && fc_game_readable(masks,1024));
    for (unsigned i=0;i<514;i++) assert(!fc_get_u8(0x4a3b08+i));
    assert(!fc_get_u32(0x50e380) && fc_get_u32(0x50e384)==0x00f800);
    assert(fc_get_u32(0x50e3c4)==0x00f800 && fc_get_u32(0x50e3c8)==0xf8000000);
    assert(fc_get_u32(0x50e3cc)==0x00f80000 && fc_get_u32(0x50e3fc)==0x78787800);
    assert(!fc_get_u32(PC_RULE_TABLE) && !fc_get_u32(PC_RULE_COUNT));
    fc_begin_level_entities();
    scripts();
    terrain(mode ? 0x20000 : 0,mode ? 0x40000 : 0);
    entities();
    if (mode==1) fc_release_pyramid();
    fc_set_u32(PC_WEAPON_COUNT,3);
    fc_set_u32(PC_CADENCE_CONFIG_COUNT,5);
    fc_release_fragments();
    fc_end_level_entities();
    assert(!fc_get_u32(PC_REGION_HEAD) && !fc_get_u32(0x4a1d44));
    assert(!fc_get_u32(PC_RULE_TABLE) && !fc_get_u32(PC_RULE_COUNT));
    assert(!fc_get_u32(PC_PYR_DEFINITIONS) && !fc_get_u32(PC_PYR_COUNT));
    assert(!fc_get_u32(PC_SPRITE_GRID) && !fc_get_u32(PC_PROP_GRID));
    fc_end_level_data();
    assert(!fc_get_u32(PC_WEAPON_COUNT) && !fc_get_u32(PC_CADENCE_CONFIG_COUNT));
    fc_clear_descriptors();
    fc_end_level_math();
    /* The three fixed pools remain. Everything else must coalesce into
       one span starting at the same address as the first allocation. */
    uint32_t remaining=0x2d0000-(150*360+400*252+150*280+3*24);
    assert(fc_pool_alloc(remaining-4,2)==first);
    fc_pool_free(first);
    fc_arena_release_pools();
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    for (unsigned mode=0;mode<3;mode++) visit(mode);
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
