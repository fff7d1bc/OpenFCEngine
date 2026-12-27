/* Exercise section binding and the two animation clocks on synthetic records. */
#include "record_setup.h"
#include "resources/level_terrain.h"
#include "resources/descriptor_list.h"
#include "resources/game_pool.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/effects/animation_channels.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include <assert.h>

enum { DIRECTORY=TEST_RECORD(0x5000), SURFACE=TEST_RECORD(0x6000), PALETTE=TEST_RECORD(0x7000) };

static uint32_t descriptor(unsigned id) {
    uint32_t item=fc_pool_alloc(64+1600,2);
    assert(item);
    memset(fc_game_pointer(item),0,64+1600);
    fc_set_u32(item,item+64);
    fc_set_u32(item+PC_RESOURCE_ID,id);
    fc_set_u32(item+32,1600);
    uint32_t section=item+64;
    fc_set_u32(section,0x53656374);
    fc_set_u32(section+4,1536);
    fc_set_u32(section+8,0x00040005);
    fc_set_u16(section+970,1);
    uint32_t light=section+1536;
    fc_set_u32(light,0x534c4658);
    fc_set_u32(light+4,12);
    fc_set_u32(light+8,0x100001ff);
    uint32_t list=light+12;
    fc_set_u32(list,0x53635441);
    fc_set_u32(list+4,52);
    fc_set_u32(list+8,1);
    uint32_t p=list+12;
    fc_set_u8(p,3);
    fc_set_u8(p+2,1);
    fc_set_u8(p+3,1);
    fc_set_u16(p+4,9);
    fc_set_u16(p+6,3);
    fc_set_u32(p+12,4);
    for (unsigned i=0;i<12;i++) fc_set_u16(p+16+2*i,50+i);
    return item;
}

static void sections(void) {
    fc_set_u32(PC_TERRAIN_SECTIONS,DIRECTORY);
    uint32_t first=descriptor(1),section=first+64,list=section+1548;
    assert(fc_load_level_section(first));
    assert(fc_get_u32(DIRECTORY+4)==section);
    assert(fc_get_u32(section+8)==section+1492);
    assert(fc_get_u32(section)==section+1500);
    assert(fc_get_u32(section+4)==section+1510);
    assert(fc_get_u8(section+PC_SECTION_LIGHT_GRID)==0);
    assert(fc_get_u8(PC_LIGHT_GRID_COUNT)==1 && fc_get_u8(PC_GRID_DYNAMIC)==1);
    assert(fc_get_u32(PC_LIGHT_GRIDS)==0x10000103);
    assert(fc_get_u32(PC_TERRAIN_MATERIALS)==list);
    assert(fc_get_u32(list+20)==list+28);
    assert(fc_get_u32(list+24)==section+1496);
    fc_tick_materials(2);
    assert(fc_get_u8(list+13)==0 && fc_get_u16(list+18)==1);
    fc_tick_materials(1);
    assert(fc_get_u8(list+13)==2 && fc_get_u16(list+18)==9);
    for (unsigned i=0;i<4;i++) assert(fc_get_u16(section+1496+2*i)==58+i);

    /* A repeated light uses the latest matching slot. */
    fc_set_u8(PC_LIGHT_GRID_COUNT,2);
    fc_set_u32(PC_LIGHT_GRIDS+4,0x10000103);
    uint32_t second=descriptor(103),node=second+64+1548;
    fc_set_u8(node+14,17);
    fc_set_u16(node+16,16);
    assert(fc_load_level_section(second));
    assert(fc_get_u32(PC_TERRAIN_MATERIALS)==node && fc_get_u32(node)==list);
    assert(fc_get_u8(second+64+PC_SECTION_LIGHT_GRID)==1);
    assert(fc_get_u16(node+16)==131072/(3*16));
    assert(fc_get_u8(PC_LIGHT_GRID_COUNT)==2);
    assert(fc_get_u32(first+PC_RESOURCE_NEXT)==second);

    uint32_t invalid=descriptor(2);
    fc_set_u32(invalid+64+4,0);
    assert(!fc_load_level_section(invalid));
    assert(!fc_load_level_section(descriptor(104)));
    invalid=descriptor(2);
    fc_set_u32(invalid+64+1548+24,UINT32_MAX);
    fc_set_u32(invalid+64+1536+8,9);
    assert(!fc_load_level_section(invalid));
    assert(!fc_get_u32(DIRECTORY+8) && fc_get_u8(PC_LIGHT_GRID_COUNT)==2);
    assert(fc_get_u32(PC_TERRAIN_MATERIALS)==node);
    assert(fc_get_u32(PC_DESCRIPTOR_TAIL)==second);
    fc_set_u32(PC_TERRAIN_MATERIALS,0);
    fc_clear_descriptors();
}

static void grid(void) {
    fc_set_u8(PC_GRID_CLOCK,1);
    memset(fc_game_pointer(PC_GRID_REMAINING),5,256);
    fc_set_u8(PC_GRID_REMAINING+3,1);
    fc_set_u8(PC_GRID_REMAINING+4,3);
    fc_set_u8(PC_GRID_REMAINING+5,0);
    FcRandomState expected=*fc_random_state();
    unsigned a=64+(fc_draw(&expected.stream[0]).value&63);
    unsigned b=64+(fc_draw(&expected.stream[0]).value&63);
    fc_tick_materials(11);
    assert(fc_get_u8(PC_GRID_CLOCK)==3);
    assert(fc_get_u8(PC_GRID_REMAINING)==2 && fc_get_u8(PC_GRID_REMAINING+4)==0);
    assert(fc_get_u8(PC_GRID_PEAKS+3)==a && fc_get_u8(PC_GRID_REMAINING+3)==2*a);
    assert(fc_get_u8(PC_GRID_PEAKS+5)==b && fc_get_u8(PC_GRID_REMAINING+5)==2*b);
    assert(!memcmp(fc_random_state(),&expected,sizeof expected));
    fc_set_u8(PC_GRID_DYNAMIC,0);
}

static void channels(void) {
    uint32_t p=SURFACE+12,q=SURFACE+128;
    fc_set_u32(SURFACE,q-12);
    fc_set_u32(SURFACE+8,1);
    fc_set_u8(p,4);
    fc_set_u8(p+2,17);
    fc_set_u16(p+4,24);
    fc_set_u32(p+8,p+40);
    fc_set_u32(p+12,p+72);
    fc_set_u32(q-4,1);
    fc_set_u8(q,3);
    fc_set_u8(q+1,2);
    fc_set_u8(q+2,2);
    fc_set_u16(q+4,20);
    fc_set_u16(q+6,7);
    fc_set_u32(q+8,q+24);
    fc_set_u32(q+12,q+32);
    fc_set_u16(q+30,123);
    fc_set_u32(PC_TERRAIN_MATERIALS,SURFACE);
    fc_tick_materials(3);
    assert(fc_get_u16(p+6)==9 && fc_get_u16(q+6)==4);
    fc_set_u32(PC_TERRAIN_MATERIALS,0);
    fc_set_u32(PC_MODEL_SURFACES,SURFACE);
    fc_tick_surfaces(3);
    assert(fc_get_u16(p+6)==18 && fc_get_u16(q+6)==15);
    assert(fc_get_u8(q+1)==1 && fc_get_u8(q+3)==2);
    /* The three sequential reads see the word just written. */
    for (unsigned i=0;i<3;i++) assert(fc_get_u16(q+32+2*i)==123);
    fc_set_u8(q+3,4);
    fc_tick_surfaces(500);
    assert(fc_get_u16(q+6)==15);
    fc_set_u32(PC_MODEL_SURFACES,0);
    fc_set_u32(PC_MODEL_PALETTES,PALETTE);
    fc_set_u32(PALETTE+4,PALETTE+40);
    fc_set_u32(PALETTE+8,2);
    fc_set_u8(PALETTE+12,1);
    fc_set_u8(PALETTE+13,2);
    fc_set_u8(PALETTE+14,128);
    fc_set_u8(PALETTE+18,255);
    fc_set_u32(0x511ee4,512);
    fc_tick_surfaces(0);
    assert(fc_get_u8(PALETTE+57)==65 && fc_get_u8(PALETTE+58)==128);
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    fc_arena_reset();
    fc_random_seed(1234);
    sections();
    grid();
    channels();
    fc_arena_release_pools();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
