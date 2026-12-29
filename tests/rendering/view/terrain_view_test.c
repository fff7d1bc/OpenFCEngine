/* Synthetic 5 x 5 view with a shared section, one visible tile group,
   a missing height and a folded light grid. */
#include <stdint.h>
void fc_prepare_terrain(uint32_t z,uint32_t x,uint32_t table,uint32_t basis[9]);
void fc_draw_terrain(uint32_t z,uint32_t x,uint32_t table,const uint32_t basis[9]);
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/rewrite_terrain_packet.h"
#include "rendering/opengl/wide.h"
#include "rendering/opengl/shadow.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "platform/records.h"
#include <assert.h>

enum {
    CAMERA=0x500000, GRID=0x500100, DIRECTORY=0x500300, SECTION=0x500400,
    TABLE=0x501000, BASIS=0x501200, POINTS=0x502000, SHEET=0x504000,
    MATERIAL=0x504100, UV=0x504200, PACKETS=0x505000
};
static uint8_t tables[65536],lights[65536],world[65536],globals[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [0x48]={tables,sizeof tables},[0x4a]={lights,sizeof lights},
    [0x50]={world,sizeof world},[0x51]={globals,sizeof globals}
};

static unsigned views,sections,faces,attempts,limit;
int fc_wide_margin(void) { return 0; }
int fc_wide_packet_room(void) { return attempts++<limit; }

void fc_shadow_begin(uint32_t z,uint32_t x,uint32_t table) {
    assert(!z && !x && table==TABLE);
    views++;
    sections=faces=attempts=0;
}

void fc_shadow_section(uint32_t samples,uint32_t points,uint32_t origin) {
    assert(samples==SECTION && points==POINTS && origin==TABLE+8);
    sections++;
}

void fc_shadow_face(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    assert(packet==PACKETS+faces*FC_DRAW_PACKET_BYTES && packet==fc_get_u32(FC_DRAW_CURSOR));
    assert(a>POINTS && b==a+24 && c==a+432 && d==a+408);
    faces++;
}

static void visibility(void) {
    fc_set_u32(PC_VIEW,CAMERA);
    fc_set_u32(PC_TERRAIN_GRID,GRID);
    fc_set_u32(PC_TERRAIN_SECTIONS,DIRECTORY);
    fc_set_u32(PC_TERRAIN_POINTS,POINTS);
    fc_set_u32(GRID+PC_TERRAIN_WIDTH,5);
    for (unsigned i=0;i<25;i++) fc_set_u32(GRID+PC_TERRAIN_FIRST_CELL+4*i,4);
    fc_set_u32(DIRECTORY+4,SECTION);
    for (unsigned i=0;i<21;i++) fc_set_u16(SECTION+0x374+4*i,32767);
    for (unsigned i=0;i<3;i++) fc_set_u32(CAMERA+PC_VIEW_MATRIX+i*16,65536);
    /* The terrain uses the three eye words following the inverse basis. */
    fc_set_u32(CAMERA+124,2<<17);
    fc_set_u32(CAMERA+128,113);
    fc_set_u32(CAMERA+132,0u-(1u<<17));
    fc_prepare_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    uint32_t center=TABLE+pc_view_tile_offset(2,2);
    assert(fc_get_u32(center)==65535 && fc_get_u32(center+4)==SECTION);
    assert(!fc_get_u32(center+8) && fc_get_u32(center+12)==0u-113 && fc_get_u32(center+16)==3u<<17);
    assert(fc_get_u32(BASIS)==8192 && fc_get_u32(BASIS+16)==65536 && fc_get_u32(BASIS+32)==8192);
    fc_set_u32(CAMERA+PC_VIEW_EYE+8,100u<<17);
    fc_prepare_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    assert(!fc_get_u32(center) && fc_get_u32(center+4)==SECTION && fc_get_u32(center+16)==3u<<17);
}

static void group(void) {
    fc_set_u32(TABLE,0x8000);
    fc_set_u32(TABLE+4,SECTION);
    fc_set_u32(TABLE+8,0);
    fc_set_u32(TABLE+12,0);
    fc_set_u32(TABLE+16,3u<<17);
    fc_set_u32(SECTION+4,MATERIAL);
    fc_set_u32(SECTION+8,UV);
    fc_set_u8(SECTION+12,128);
    fc_set_u8(SECTION+PC_SECTION_SCROLL_U,1);
    fc_set_u8(SECTION+PC_SECTION_SCROLL_V,255);
    fc_set_u32(0x511ee4,64);
    fc_set_u32(PC_LIGHT_GRIDS,0x10004001);
    memset(fc_game_pointer(0x4a3b08),10,256);
    memset(fc_game_pointer(0x4a3c08),20,256);
    /* The last countdown exceeds its peak. Its folded value is 2. */
    fc_set_u8(0x4a3c08+255,6);
    fc_set_u32(FC_DRAW_SHEETS,SHEET);
    fc_set_u16(MATERIAL,0xe800);
    fc_set_u16(UV,0x01ff);
    fc_set_u8(0x48c608+1,3);
    fc_set_u8(0x48c608+2,54);
    fc_set_u8(0x48c608+3,51);
    for (unsigned i=0;i<16;i++) fc_set_u32(SECTION+1488+4*i,1);
    memset(fc_game_pointer(POINTS),0x6d,PC_TERRAIN_POINT_BYTES);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    limit=16;
    fc_draw_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    assert(views==1 && sections==1 && attempts==16 && faces==15);
    assert(fc_get_u8(POINTS+7)==1 && fc_get_u16(POINTS)==0x6d6d);
    assert(fc_get_u8(POINTS+24*4+7)==2 && fc_get_u8(POINTS+24*5+7)==0x6d);
    assert(fc_get_u8(POINTS+24*(17*4+4)+7)==2 && fc_get_u8(POINTS+24*(17*5)+7)==0x6d);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+15*FC_DRAW_PACKET_BYTES);
    assert(fc_get_u16(FC_TERRAIN_SCROLL)==0x1a01 && fc_get_u16(PACKETS+FC_DRAW_UV)==0x1c00);
    assert(fc_get_u8(FC_TERRAIN_LIGHTS+255)==65);
    for (unsigned i=0;i<4;i++) assert(fc_get_u8(fc_draw_colour(PACKETS,i))==69);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    limit=2;
    fc_draw_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    assert(views==2 && sections==1 && attempts==16 && faces==1);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+FC_DRAW_PACKET_BYTES);
}

int main(void) {
    visibility();
    group();
    return 0;
}
