/* Exercise stock and expanded cameras against a shared map section and
   a rigid triangle. The display copy must leave the simulation's camera,
   model points and material records exactly as the stock draw made them. */
#include "platform/records.h"
#include "platform/rewrite_display_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/view/terrain.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/rewrite_terrain_packet.h"
#include "rendering/opengl/wide.h"
#include "rendering/opengl/shadow.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/rewrite_model_layout.h"
#include "core/startup/native_initial_geometry.h"
#include "rendering/effects/rewrite_cloud_layout.h"
#include <assert.h>

enum { CAMERA=0x500000, GRID=0x500100, DIRECTORY=0x500300, SECTION=0x500400,
       TABLE=0x501000, BASIS=0x501200, POINTS=0x502000, SHEET=0x504000,
       MATERIAL=0x504100, UV=0x504200, PACKETS=0x505000 };
static unsigned begin,sections,faces;
static int margin;
int fc_scene_wide(void) { return margin; }
int fc_scene_capturing(void) { return 1; }

void fc_shadow_begin(uint32_t z,uint32_t x,uint32_t table) {
    if (fc_wide_running()) return;
    assert(!z && !x && table==TABLE);
    begin++;
    sections=faces=0;
}

void fc_shadow_section(uint32_t samples,uint32_t points,uint32_t origin) {
    if (fc_wide_running()) return;
    assert(samples==SECTION && points==POINTS && origin==TABLE+8);
    sections++;
}

void fc_shadow_face(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    if (fc_wide_running()) return;
    assert(packet==PACKETS+faces*FC_DRAW_PACKET_BYTES);
    assert(a>=POINTS && b==a+24 && c==a+432 && d==a+408);
    faces++;
}

static void map(void) {
    fc_set_u32(PC_VIEW,CAMERA);
    fc_set_u32(PC_TERRAIN_GRID,GRID);
    fc_set_u32(PC_TERRAIN_SECTIONS,DIRECTORY);
    fc_set_u32(PC_TERRAIN_POINTS,POINTS);
    fc_set_u32(GRID,1);
    fc_set_u32(GRID+PC_TERRAIN_WIDTH,6);
    fc_set_u32(GRID+PC_TERRAIN_HEIGHT,6);
    for (unsigned i=0;i<36;i++) fc_set_u32(GRID+PC_TERRAIN_FIRST_CELL+4*i,4);
    fc_set_u32(DIRECTORY+4,SECTION);
    for (unsigned i=0;i<3;i++) fc_set_u32(CAMERA+PC_VIEW_MATRIX+i*16,65536);
    fc_set_u32(CAMERA+PC_VIEW_EYE,2<<17);
    fc_set_u32(CAMERA+PC_VIEW_EYE+8,0u-(1u<<17));
    fc_set_u32(SECTION+4,MATERIAL);
    fc_set_u32(SECTION+8,UV);
    fc_set_u32(FC_DRAW_SHEETS,SHEET);
    fc_set_u16(MATERIAL,0xe800);
    fc_set_u8(FC_TERRAIN_SHAPES+1,3);
    fc_set_u8(FC_TERRAIN_SHAPES+2,54);
    fc_set_u8(FC_TERRAIN_SHAPES+3,51);
    for (unsigned i=0;i<21;i++) fc_set_u16(SECTION+0x374+4*i,32767);
    for (unsigned i=0;i<16;i++) fc_set_u32(SECTION+1488+4*i,1);
    fc_prepare_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    memset(fc_game_pointer(TABLE),0,PC_VIEW_STRIDE);
    fc_set_u32(TABLE,0x8000);
    fc_set_u32(TABLE+4,SECTION);
    fc_set_u32(TABLE+16,3u<<17);
    fc_set_u32(FC_DRAW_RECORDS,PACKETS);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u8(PC_DISPLAY_RGB565,1);
}

static uint32_t triangle(void) {
    uint32_t instance=fc_game_allocate(1024);
    uint32_t model=instance+128,boxes=model+64,vertices=boxes+32,points=vertices+8;
    uint32_t normals=points+32,links=normals+12,radii=links+16,material=radii+8;
    assert(instance);
    memset(fc_game_pointer(instance),0,1024);
    fc_set_u32(instance,model);
    for (unsigned i=0;i<3;i++) fc_set_u32(instance+PC_SHAPE_BASIS+i*16,65536);
    fc_set_u32(instance+PC_SHAPE_ORIGIN,fc_get_u32(CAMERA+PC_VIEW_EYE));
    fc_set_u32(instance+PC_SHAPE_ORIGIN+8,fc_get_u32(CAMERA+PC_VIEW_EYE+8)+150000);
    fc_set_u32(instance+PC_SHAPE_VOLUME_RADIUS,16384);
    fc_set_u32(model+PC_MODEL_FEATURES,1);
    fc_set_u32(model+PC_MODEL_BOXES,boxes);
    fc_set_u32(model+PC_MODEL_VERTICES,vertices);
    fc_set_u32(model+PC_MODEL_NORMALS,normals);
    fc_set_u32(model+PC_MODEL_LINKS,links);
    fc_set_u32(model+PC_MODEL_RADII,radii);
    fc_set_u32(model+PC_MODEL_MATERIALS,material);
    fc_set_u32(vertices,1);
    fc_set_u32(vertices+4,points);
    fc_set_u32(points,3);
    for (unsigned i=0;i<3;i++) {
        fc_set_u16(points+4+8*i,i?500:-500);
        fc_set_u16(points+6+8*i,i==2?-500:500);
    }
    fc_set_u32(normals,1);
    fc_set_u32(normals+4,normals+8);
    fc_set_u32(links,1);
    fc_set_u32(links+4,0x303);
    fc_set_u32(links+8,0x020100);
    fc_set_u32(radii,1);
    fc_set_u32(material,0x735231);
    fc_set_u32(MODEL_CLIP,instance+384);
    fc_set_u32(MODEL_POINTS,instance+400);
    return instance;
}

static void draw(uint32_t instance,int extra,int full) {
    margin=extra;
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_wide_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    assert(sections==1 && faces==16);
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    uint32_t attributes=0;
    for (unsigned i=0;i<4;i++) {
        fc_set_u32(instance+PC_SHAPE_ORIGIN,fc_get_u32(CAMERA+PC_VIEW_EYE)+i*30000);
        int visible=fc_wide_model(instance,&attributes,1);
        assert(visible==(i<3));
        assert(fc_get_u32(FC_DRAW_CURSOR)==packet+(i<2?FC_DRAW_PACKET_BYTES:0));
        assert(fc_get_u8(instance+384)==(i<2?0xc0:0x80));
        if (i<2) assert(fc_get_u8(packet+FC_DRAW_COMMAND)==0x23);
        packet=fc_get_u32(FC_DRAW_CURSOR);
    }
    fc_wide_hud_next(-1);
    fc_set_u32(packet,0x80);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x80);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    fc_wide_hud_next(0);
    fc_wide_capture(full);
    uint32_t mapped=fc_wide_address(packet);
    if (extra && !full) {
        assert(fc_wide_head(PACKETS)>=FC_DRAW_SCRATCH);
        assert(mapped>=FC_DRAW_SCRATCH && fc_get_u8(mapped+FC_DRAW_COMMAND)==0x80);
        assert(!fc_wide_address(PACKETS+FC_DRAW_PACKET_BYTES));
    } else {
        assert(fc_wide_head(PACKETS)==PACKETS && mapped==packet);
    }
    assert(fc_wide_hud_side(mapped)==(extra && full?0:-1));
    assert(fc_get_u32(FC_DRAW_CURSOR)==packet+FC_DRAW_PACKET_BYTES);
    assert(fc_get_u32(PC_TERRAIN_POINTS)==POINTS);
    assert(fc_get_u32(MODEL_CLIP)==instance+384 && fc_get_u32(MODEL_POINTS)==instance+400);
}

/* Both effects can be recycled before capture. The expanded view must
   retain the accepted values without adding anything to the stock list. */
static void margin_effects(int split,int width) {
    enum { CLOUD=0x504300, CELL=0x504400, GLOW=0x504500, STRIDE=FC_DRAW_PACKET_BYTES };
    margin=width;
    fc_set_u8(PC_SPLIT,split);
    fc_set_u32(PC_PLAYER_COUNT,1+split);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_wide_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    uint32_t low=fc_get_u32(FC_DRAW_CURSOR),high=low+STRIDE,tail=high+STRIDE;
    fc_set_u32(low,256);
    fc_set_u32(high,16000);
    fc_set_u32(FC_DRAW_CURSOR,tail);

    fc_set_u8(CLOUD+PC_CLOUD_DRAW,24);
    fc_set_u16(CELL+PC_CELL_AGE_SIZE,5u<<13);
    fc_set_u8(CELL+PC_CELL_RED,9);
    fc_set_u8(CELL+PC_CELL_GREEN,17);
    fc_set_u8(CELL+PC_CELL_BLUE,81);
    FcProjectedPoint point={-5,901,2048,0};
    fc_wide_cloud(CLOUD,CELL,NULL,8);
    fc_wide_cloud(CLOUD,CELL,&point,8);
    fc_set_u8(CELL+PC_CELL_RED,0);
    point.x=7;
    fc_wide_cloud(CLOUD,CELL,&point,8);
    point.x=-5;
    point.y=-1;
    fc_wide_cloud(CLOUD,CELL,&point,8);
    point.y=901;
    point.z=256;
    fc_wide_cloud(CLOUD,CELL,&point,8);

    fc_set_u16(GLOW+PC_FX_WIDTH,24);
    fc_set_u32(GLOW+120,0x12345678);
    fc_set_u32(GLOW+124,0x567890ab);
    fc_set_u8(GLOW+142,8);
    point=(FcProjectedPoint){split?373:714,0,2048,0};
    assert(!fc_wide_glow(GLOW,NULL));
    fc_set_u8(GLOW+140,4);
    assert(!fc_wide_glow(GLOW,&point));
    fc_set_u8(GLOW+140,2);
    uint32_t emitted=fc_wide_glow(GLOW,&point);
    assert(emitted>=FC_DRAW_SCRATCH);
    assert(fc_get_u32(emitted)==1536);
    assert(fc_get_u16(fc_draw_x(emitted,0))==(split?1386:2708));
    assert(fc_get_u16(fc_draw_y(emitted,0))==960);
    fc_set_u32(GLOW+120,0);
    assert(fc_get_u32(FC_DRAW_CURSOR)==tail);
    fc_wide_capture(0);
    uint32_t saved=fc_wide_address(high)+STRIDE;
    assert(saved>=FC_DRAW_SCRATCH && fc_wide_address(tail)==saved+9*STRIDE);
    assert(fc_get_u8(saved+FC_DRAW_COMMAND)==0x3d && fc_get_u8(saved+FC_DRAW_BLEND)==2);
    assert((int16_t)fc_get_u16(fc_draw_x(saved,0))==-2 && fc_get_u16(fc_draw_y(saved,0))==225);
    assert(fc_get_u16(fc_draw_x(saved,1))==5 && fc_get_u16(fc_draw_y(saved,1))==5);
    assert(fc_get_u32(fc_draw_colour(saved,0))==0x51110900);
    for (unsigned i=1;i<=8;i++) {
        uint32_t fan=saved+i*STRIDE;
        assert(fc_get_u8(fan+FC_DRAW_COMMAND)==0x5b);
        assert(fc_get_u32(fc_draw_colour(fan,0))==0x12345600);
        assert(fc_get_u32(fc_draw_colour(fan,1))==0x567890ab);
    }
    assert(fc_get_u32(low)==256 && fc_get_u32(high)==16000 && fc_get_u32(FC_DRAW_CURSOR)==tail);
}

int main(void) {
    assert(fc_game_storage_begin());
    fc_geo_math(fc_game_pointer(FC_WORLD_START));
    map();
    uint32_t instance=triangle();
    fc_set_u32(PC_PLAYER_COUNT,1);
    draw(instance,0,0);
    static uint8_t stock[FC_WORLD_BYTES],actor[1024];
    memcpy(stock,fc_game_pointer(FC_WORLD_START),sizeof stock);
    memcpy(actor,fc_game_pointer(instance),sizeof actor);
    draw(instance,427,0);
    assert(!memcmp(stock,fc_game_pointer(FC_WORLD_START),sizeof stock));
    assert(!memcmp(actor,fc_game_pointer(instance),sizeof actor));
    draw(instance,427,1);
    assert(begin==3);
    /* The edge of this small map leaves capacity for an extra fan. */
    fc_set_u32(CAMERA+PC_VIEW_EYE,0);
    margin_effects(0,427);
    margin_effects(0,256);
    margin_effects(1,214);
    margin_effects(1,128);
    fc_wide_close();
    assert(!fc_game_readable(FC_DRAW_SCRATCH,1));
    fc_game_storage_end();
    return 0;
}
