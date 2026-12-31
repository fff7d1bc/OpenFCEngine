/* Exercise stock and expanded cameras against a shared map section and
   a rigid triangle. The display copy must leave the simulation's camera,
   model points and material records exactly as the stock draw made them. */
#include "platform/records.h"
/* The desktop renderer is linked to the test allocator here. */
uint32_t fc_game_allocate(uint32_t bytes);
void fc_game_release(uint32_t key);
#include "platform/rewrite_display_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/actors/actor_catalog.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/rewrite_terrain_packet.h"
#include "rendering/opengl/wide.h"
#include "rendering/opengl/occlusion.h"
#include "rendering/opengl/shadow.h"
#include "rendering/models/rewrite_model_layout.h"
#include "math/normal_table.h"
#include "initial_world.h"
#include "rendering/effects/rewrite_cloud_layout.h"
#include <assert.h>

/* These adapters coexist with the other module tests' camera doubles. */
void fc_check_restore(int full);
void fc_wide_capture(int full_width);
void fc_test_local_pilots(int focus,int owner);
void real_wide_world_end(void);
int real_wide_running(void);
int real_wide_margin(void);
int real_wide_packet_room(void);
int real_wide_fan_room(uint32_t cap);
int fc_wide_running(void) { return real_wide_running(); }
int fc_wide_margin(void) { return real_wide_margin(); }
int fc_wide_packet_room(void) { return real_wide_packet_room(); }
static int fc_wide_fan_room(uint32_t cap) { return real_wide_fan_room(cap); }
void fc_copy_occluders(int expanded,struct fc_occlusion_list *out);
static const struct fc_occlusion_list *fc_wide_occluders(int expanded){
    static struct fc_occlusion_list lists[2];
    fc_copy_occluders(expanded,&lists[expanded]);
    return &lists[expanded];
}
uint32_t real_wide_address(uint32_t original);
uint32_t fc_wide_address(uint32_t original) { return real_wide_address(original); }
void fc_prepare_terrain(uint32_t z,uint32_t x,uint32_t table,uint32_t basis[9]);
void real_wide_terrain(uint32_t z,uint32_t x,uint32_t table,const uint32_t basis[9]);
int real_wide_model(uint32_t instance,const void *attributes,uint32_t groups);
void real_wide_hud_next(int side);
typedef struct { int16_t x,y,z; uint16_t flags; } FcProjectedPoint;
_Static_assert(sizeof(FcProjectedPoint)==8,"packed point stride");
uint32_t real_wide_glow(uint32_t instance,const FcProjectedPoint *view);
void real_wide_cloud(uint32_t owner,uint32_t cell,const FcProjectedPoint *view,uint8_t flag);

enum { CAMERA=0x500000, GRID=0x500100, DIRECTORY=0x500300, SECTION=0x500400,
       TABLE=0x501000, BASIS=0x501200, POINTS=0x502000, SHEET=0x504000,
       MATERIAL=0x504100, UV=0x504200, PACKETS=0x505000 };
static unsigned begin,sections,faces;
static uint32_t decal_cells;
enum { ACCEPT, REFUSE_FACE, REFUSE_DECAL };
static int margin,reject,emit_decal,focused_margin,original;
int fc_scene_wide(void) { return margin; }
int fc_scene_capturing(void) { return !original; }

void fc_shadow_begin(uint32_t z,uint32_t x,uint32_t table) {
    if (fc_wide_running()) return;
    assert(!z && !x && table==TABLE);
    begin++;
    sections=faces=0;
    decal_cells=0;
}

void fc_draw_margin_decals(uint32_t column,uint32_t row,uint32_t mask,uint32_t width) {
    assert(width==(uint32_t)(focused_margin?focused_margin:margin));
    /* All shifted windows overlap on this small map. Visit each cell once. */
    assert(fc_wide_running() && fc_wide_margin()==(int)width && mask);
    assert(row<FC_VIEW_TILES && column<FC_VIEW_TILES);
    uint32_t bit=1u<<(row*FC_VIEW_TILES+column);
    assert(!(decal_cells&bit));
    if (emit_decal && !decal_cells) {
        uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
        assert(fc_wide_packet_room());
        fc_set_u32(packet,1000);
        fc_set_u8(packet+FC_DRAW_COMMAND,0x55);
        fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
        /* Fail after the last terrain window. Only finish sees this
           refusal, even though the cursor still describes valid packets. */
        if (reject==REFUSE_DECAL) assert(!fc_wide_fan_room(3));
    }
    decal_cells|=bit;
}

void fc_shadow_section(uint32_t samples,uint32_t points,uint32_t origin) {
    if (fc_wide_running()) return;
    assert(samples==SECTION && points==POINTS && origin==TABLE+8);
    sections++;
}

void fc_shadow_face(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    if (fc_wide_running()) {
        if (reject==REFUSE_FACE) assert(!fc_wide_fan_room(3));
        return;
    }
    assert(packet==fc_get_u32(FC_DRAW_RECORDS)+faces*FC_DRAW_PACKET_BYTES);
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
    fc_set_u8(PC_TERRAIN_FACE_CORNERS+1,3);
    fc_set_u8(PC_TERRAIN_FACE_CORNERS+2,54);
    fc_set_u8(PC_TERRAIN_FACE_CORNERS+3,51);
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
    uint32_t actor=fc_game_allocate(PC_ACTOR_MODEL+1024);
    assert(actor);
    memset(fc_game_pointer(actor),0,PC_ACTOR_MODEL+1024);
    uint32_t instance=actor+PC_ACTOR_MODEL;
    uint32_t model=instance+128,boxes=model+64,vertices=boxes+32,points=vertices+8;
    uint32_t normals=points+32,links=normals+12,radii=links+16,material=radii+8;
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

static uint32_t terrain(void) {
    margin=427;
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    real_wide_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    assert(!fc_wide_running() && sections==1 && faces==16);
    return fc_get_u32(FC_DRAW_CURSOR);
}

/* The already prepared stock view uses the first section. The expanded
   view discovers another light grid, scroll and UVs during preparation. */
static void terrain_changes(void) {
    uint32_t other=fc_game_allocate(1600);
    assert(other);
    memcpy(fc_game_pointer(other),fc_game_pointer(SECTION),1600);
    fc_set_u32(DIRECTORY+4,other);
    fc_set_u8(other+PC_SECTION_LIGHT_GRID,1);
    fc_set_u8(other+PC_SECTION_SCROLL_U,1);
    fc_set_u8(other+PC_SECTION_SCROLL_V,2);
    fc_set_u32(PC_MISSION_CLOCK,64);
    fc_set_u32(PC_LIGHT_GRIDS,0x10001100);
    fc_set_u32(PC_LIGHT_GRIDS+4,0x10004400);
    /* A refusal must neither publish the private list nor carry into
       the next successful draw. Reject before and after the decals. */
    const int attempts[]={ACCEPT,REFUSE_FACE,REFUSE_DECAL,ACCEPT};
    for (unsigned i=0;i<sizeof attempts/sizeof *attempts;i++) {
        reject=attempts[i];
        emit_decal=reject!=ACCEPT;
        uint32_t end=terrain();
        assert(!!decal_cells==(reject!=REFUSE_FACE));
        assert(!fc_wide_margin() && fc_get_u32(PC_TERRAIN_POINTS)==POINTS);
        assert(end==PACKETS+faces*FC_DRAW_PACKET_BYTES);
        emit_decal=0;
        assert(fc_get_u8(PC_LIGHT_GRID_CURRENT)==0 && !fc_get_u16(FC_TERRAIN_SCROLL));
        for (unsigned i=0;i<256;i++) assert(fc_get_u8(FC_TERRAIN_LIGHTS+i)==0x11);
        for (unsigned i=0;i<8;i++) assert(!fc_get_u8(FC_TERRAIN_UV_SCRATCH+i));
        assert(fc_get_u8(PACKETS+FC_DRAW_COLOUR)==0x11 && !fc_get_u16(PACKETS+FC_DRAW_UV));
        fc_wide_capture(0);
        uint32_t head=fc_wide_head(PACKETS);
        if (reject) assert(head==PACKETS);
        else {
            assert(head>=FC_DRAW_SCRATCH && fc_wide_address(end)>head);
            assert(fc_get_u8(head+FC_DRAW_COLOUR)==0x44 && fc_get_u16(head+FC_DRAW_UV)==0x0201);
        }
    }
    reject=0;
    fc_set_u32(DIRECTORY+4,SECTION);
    fc_game_release(other);
}

/* The source sphere misses the original side plane. Only the expanded
   camera composes the rig, down to slot seven and normal 255. */
enum mesh { PLAIN, SHARED_FLAGS, RIG, REFLECTION, FAN };
static void outside_model(enum mesh type) {
    uint32_t instance=triangle(),model=fc_get_u32(instance);
    uint32_t attributes=0,normal=0;
    if (type==RIG) {
        uint32_t parts=instance+512,channels=instance+704;
        normal=fc_game_allocate(4+256*PC_POINT_BYTES);
        assert(normal);
        fc_set_u32(normal,256);
        fc_set_u32(fc_get_u32(model+PC_MODEL_NORMALS)+4,normal);
        fc_set_u32(model+PC_MODEL_FEATURES,1|PC_MODEL_ARTICULATED);
        fc_set_u32(model+PC_MODEL_HIERARCHY,parts);
        fc_set_u32(model+PC_MODEL_POSE_CHANNELS,channels);
        fc_set_u32(parts-12,0x33444859);
        fc_set_u32(parts-8,12+7*PC_MODEL_DESCRIPTOR_BYTES);
        fc_set_u32(channels-12,0x33444d49);
        fc_set_u32(channels-8,14);
        for (unsigned i=0;i<7;i++) {
            uint32_t row=parts+i*PC_MODEL_DESCRIPTOR_BYTES;
            fc_set_u8(row+PC_MODEL_SLOT,i+1);
            fc_set_u8(row+PC_MODEL_SELECTORS,i==6?0xbf:0x3f);
            fc_set_u8(row+PC_MODEL_NORMAL_START,i==6?255:0);
            fc_set_u8(row+PC_MODEL_NORMAL_COUNT,i==0?255:i==6);
            fc_set_u8(row+PC_MODEL_POINT_COUNT,i==6?3:0);
        }
    } else if (type==REFLECTION) {
        uint32_t block=instance+512,links=fc_get_u32(model+PC_MODEL_LINKS);
        fc_set_u32(block,1);
        fc_set_u16(block+8,4096);
        fc_set_u32(fc_get_u32(model+PC_MODEL_NORMALS)+4,block);
        fc_set_u32(links+4,0x303|FC_MODEL_REFLECT);
        fc_set_u32(fc_draw_sheet_slot(9),SHEET);
        fc_set_u32(PC_NORM_TABLE,0x508000);
    } else if (type==FAN) {
        uint32_t links=instance+512,params=instance+552;
        memcpy(fc_game_pointer(links),fc_game_pointer(fc_get_u32(model+PC_MODEL_LINKS)),16);
        fc_set_u32(model+PC_MODEL_LINKS,links);
        fc_set_u32(links,2);
        fc_set_u32(links+16,(8u<<16)|(FC_MODEL_FAN<<8));
        fc_set_u32(fc_get_u32(model+PC_MODEL_RADII)+4,params);
        fc_set_u32(params,1);
        fc_set_u16(params+4,64);
    }
    uint32_t end=terrain();
    fc_set_u32(instance+PC_SHAPE_ORIGIN,fc_get_u32(CAMERA+PC_VIEW_EYE)+68000);
    fc_set_u8(instance+PC_SHAPE_DRAW_FLAGS,FC_MODEL_CAMERA);
    fc_set_u8(MODEL_REFLECTION,0x71);
    memset(fc_game_pointer(MODEL_TRANSFORMS+PC_MATRIX_BYTES),0x39,7*PC_MATRIX_BYTES);
    memset(fc_game_pointer(PC_MODEL_NORMAL_DATA),0x67,256*PC_POINT_BYTES);
    fc_set_u32(SHEET+64,0);
    assert(!real_wide_model(instance,type==SHARED_FLAGS?fc_game_pointer(SHEET+64):&attributes,1));
    assert(!fc_wide_running() && fc_get_u32(FC_DRAW_CURSOR)==end);
    assert(fc_get_u8(MODEL_REFLECTION)==0x71);
    for (unsigned i=PC_MATRIX_BYTES;i<8*PC_MATRIX_BYTES;i++)
        assert(fc_get_u8(MODEL_TRANSFORMS+i)==0x39);
    for (unsigned i=0;i<256*PC_POINT_BYTES;i++) assert(fc_get_u8(PC_MODEL_NORMAL_DATA+i)==0x67);
    fc_wide_capture(0);
    uint32_t last=fc_wide_address(end)-FC_DRAW_PACKET_BYTES;
    if (type==FAN) {
        for (unsigned i=0;i<8;i++,last-=FC_DRAW_PACKET_BYTES)
            assert(fc_get_u8(last+FC_DRAW_COMMAND)==0x5b);
    }
    assert(last>=FC_DRAW_SCRATCH && fc_get_u8(last+FC_DRAW_COMMAND)==0x23);
    if (type==REFLECTION) assert(fc_get_u8(last-FC_DRAW_PACKET_BYTES+FC_DRAW_COMMAND)==0x83);
    if (normal) fc_game_release(normal);
    fc_game_release(instance-PC_ACTOR_MODEL);
}

/* A registered moving deck has one stock quad. The same mesh at the
   edge of the camera adds a second quad only to the expanded list. */
static void deck(void) {
    uint32_t instance=triangle(),actor=instance-PC_ACTOR_MODEL,model=fc_get_u32(instance);
    uint32_t vertices=fc_get_u32(model+PC_MODEL_VERTICES);
    uint32_t points=fc_get_u32(vertices+4),links=fc_get_u32(model+PC_MODEL_LINKS);
    uint32_t normals=instance+704;
    fc_set_u32(model+PC_MODEL_NORMALS,normals);
    fc_set_u32(normals,1);
    fc_set_u32(normals+4,normals+8);
    fc_set_u32(points,4);
    fc_set_u16(points+4+3*8,-500);
    fc_set_u16(points+6+3*8,-500);
    fc_set_u16(points+8+3*8,0);
    fc_set_u32(links+4,0x484);
    fc_set_u32(links+8,0x03020100);
    fc_set_u32(fc_get_u32(model+PC_MODEL_MATERIALS)+12,SHEET);
    fc_set_u32(SHEET+36,7u<<16);
    fc_set_u8(actor+PC_ACTOR_CLASS,FC_CLASS_MOVING_SUPPORT);
    fc_set_u32(actor+PC_ACTOR_METHOD,FC_ACTOR_MOVING_SUPPORT);
    fc_set_u32(PC_PLATFORM_SUPPORT_COUNT,1);
    fc_set_u32(PC_PLATFORM_SUPPORT_LIST,actor);
    uint32_t first=terrain();
    assert(real_wide_model(instance,fc_game_pointer(actor+PC_ACTOR_FLAGS),1));
    fc_set_u32(instance+PC_SHAPE_ORIGIN,fc_get_u32(CAMERA+PC_VIEW_EYE)+60000);
    assert(real_wide_model(instance,fc_game_pointer(actor+PC_ACTOR_FLAGS),1));
    assert(fc_get_u32(FC_DRAW_CURSOR)==first+FC_DRAW_PACKET_BYTES);
    fc_wide_capture(0);
    const struct fc_occlusion_list *stock=fc_wide_occluders(0),*extra=fc_wide_occluders(1);
    assert(stock->count==1 && stock->face[0].packet==first && extra->count==2);
    for (unsigned i=0;i<2;i++) {
        const struct fc_occlusion_face *face=&extra->face[i];
        assert(face->packet==fc_wide_address(first)+i*FC_DRAW_PACKET_BYTES);
        assert(face->tag.role==OCC_DECK && fc_get_u8(face->packet+FC_DRAW_COMMAND)==0xa4);
        for (unsigned j=0;j<4;j++) assert(face->tag.depth[j]==9375);
    }
    fc_set_u32(PC_PLATFORM_SUPPORT_COUNT,0);
    fc_game_release(actor);
}

static void draw(uint32_t instance,int extra,int full) {
    margin=extra;
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    real_wide_terrain(0,0,TABLE,fc_game_pointer(BASIS));
    assert(sections==1 && faces==16);
    assert(!!decal_cells==!!extra);
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    uint32_t attributes=0;
    for (unsigned i=0;i<4;i++) {
        fc_set_u32(instance+PC_SHAPE_ORIGIN,fc_get_u32(CAMERA+PC_VIEW_EYE)+i*30000);
        int visible=real_wide_model(instance,&attributes,1);
        assert(visible==(i<3));
        assert(fc_get_u32(FC_DRAW_CURSOR)==packet+(i<2?FC_DRAW_PACKET_BYTES:0));
        assert(fc_get_u8(instance+384)==(i<2?0xc0:0x80));
        if (i<2) assert(fc_get_u8(packet+FC_DRAW_COMMAND)==0x23);
        packet=fc_get_u32(FC_DRAW_CURSOR);
    }
    real_wide_hud_next(-1);
    fc_set_u32(packet,0x80);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x80);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    real_wide_hud_next(0);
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

/* Fill the merged list exactly, then add a stock packet. Only the extra
   decal should drop out, leaving the full terrain and stock tail. */
static void decal_capacity(void) {
    enum { LIMIT=8192, STRIDE=FC_DRAW_PACKET_BYTES };
    uint32_t base=fc_game_allocate(FC_DRAW_CAPACITY*STRIDE);
    assert(base);
    memset(fc_game_pointer(base),0,FC_DRAW_CAPACITY*STRIDE);
    fc_set_u32(FC_DRAW_RECORDS,base);
    margin=427;
    emit_decal=1;
    unsigned terrain_packets=0;
    for (unsigned pass=0;pass<3;pass++) {
        fc_set_u32(FC_DRAW_CURSOR,base);
        real_wide_terrain(0,0,TABLE,fc_game_pointer(BASIS));
        uint32_t tail=fc_get_u32(FC_DRAW_CURSOR);
        unsigned kept=pass?LIMIT-terrain_packets-(pass==1):0;
        uint32_t end=tail+kept*STRIDE;
        assert(end-base<=FC_DRAW_CAPACITY*STRIDE);
        fc_set_u32(FC_DRAW_CURSOR,end);
        fc_wide_capture(0);
        uint32_t first=fc_wide_address(base),after=fc_wide_address(tail);
        assert(first>=FC_DRAW_SCRATCH && after>first);
        if (!pass) terrain_packets=(after-first)/STRIDE-1;
        assert(after-first==(terrain_packets+(pass!=2))*STRIDE);
        if (pass!=2) assert(fc_get_u8(after-STRIDE+FC_DRAW_COMMAND)==0x55);
        if (pass) assert(fc_wide_address(end)-first==LIMIT*STRIDE);
    }
    emit_decal=0;
    fc_set_u32(FC_DRAW_RECORDS,PACKETS);
    fc_game_release(base);
}

/* Both effects can be recycled before capture. The expanded view must
   retain the accepted values without adding anything to the stock list. */
static void margin_effects(int split,int width) {
    enum { CLOUD=0x504300, CELL=0x504400, GLOW=0x504500, STRIDE=FC_DRAW_PACKET_BYTES };
    margin=width;
    fc_set_u8(PC_SPLIT,split);
    fc_set_u32(PC_PLAYER_COUNT,1+split);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    real_wide_terrain(0,0,TABLE,fc_game_pointer(BASIS));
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
    real_wide_cloud(CLOUD,CELL,NULL,8);
    real_wide_cloud(CLOUD,CELL,&point,8);
    fc_set_u8(CELL+PC_CELL_RED,0);
    point.x=7;
    real_wide_cloud(CLOUD,CELL,&point,8);
    point.x=-5;
    point.y=-1;
    real_wide_cloud(CLOUD,CELL,&point,8);
    point.y=901;
    point.z=256;
    real_wide_cloud(CLOUD,CELL,&point,8);

    fc_set_u16(GLOW+PC_FX_WIDTH,24);
    fc_set_u32(GLOW+120,0x12345678);
    fc_set_u32(GLOW+124,0x567890ab);
    fc_set_u8(GLOW+142,8);
    point=(FcProjectedPoint){split?373:714,0,2048,0};
    assert(!real_wide_glow(GLOW,NULL));
    fc_set_u8(GLOW+140,4);
    assert(!real_wide_glow(GLOW,&point));
    fc_set_u8(GLOW+140,2);
    uint32_t emitted=real_wide_glow(GLOW,&point);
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

/* The software painter also needs expanded packets with no HD capture.
   The physical camera still names the previous submission at this point. */
static void focused(unsigned slot,int extra,int expected) {
    margin=extra;
    focused_margin=expected;
    fc_test_local_pilots((int)slot,-1);
    fc_set_u8(PC_SPLIT,1);
    fc_set_u32(PC_PLAYER_COUNT,2);
    for (unsigned pass=0;pass<3;pass++) {
        int selected=pass!=1;
        reject=pass==2;
        unsigned view=selected?slot:1-slot;
        fc_set_u32(PC_CAMERA_INDEX,1-view);
        fc_set_u32(FC_DRAW_VIEW_INDEX,view);
        fc_set_u32(FC_DRAW_CURSOR,PACKETS);
        real_wide_terrain(0,0,TABLE,fc_game_pointer(BASIS));
        uint32_t point=fc_get_u32(FC_DRAW_CURSOR),hud=point+FC_DRAW_PACKET_BYTES;
        fc_set_u32(point,2400);
        fc_set_u8(point+FC_DRAW_COMMAND,0x51);
        fc_set_u16(fc_draw_x(point,0),640);
        fc_set_u32(FC_DRAW_CURSOR,hud);
        real_wide_world_end();
        real_wide_hud_next(-1);
        fc_set_u32(hud,0);
        fc_set_u8(hud+FC_DRAW_COMMAND,0x55);
        fc_set_u16(fc_draw_x(hud,0),19);
        fc_set_u32(FC_DRAW_CURSOR,hud+FC_DRAW_PACKET_BYTES);
        real_wide_hud_next(0);
        fc_wide_capture(0);
        assert(!!decal_cells==(selected && !reject));
        assert((fc_wide_head(PACKETS)>=FC_DRAW_SCRATCH)==(selected && !reject));
        assert(fc_get_u16(fc_draw_x(fc_wide_address(point),0))==(selected?1280:640));
        if (!reject) assert(fc_get_u16(fc_draw_x(point,0))==640);
        assert(fc_get_u16(fc_draw_x(fc_wide_address(hud),0))==19);
        assert(fc_wide_hud_side(fc_wide_address(hud))==-1);
        assert(fc_get_u32(PC_CAMERA_INDEX)==1-view && fc_get_u32(FC_DRAW_VIEW_INDEX)==view);
        assert(fc_get_u32(PC_VIEW)==CAMERA && fc_get_u32(PC_TERRAIN_POINTS)==POINTS);
        assert(fc_get_u32(FC_DRAW_CURSOR)==hud+FC_DRAW_PACKET_BYTES);
        /* A tactical submission cannot inherit the last world boundary. */
        fc_set_u16(fc_draw_x(point,0),97);
        fc_wide_capture(0);
        assert(fc_wide_head(PACKETS)==PACKETS && fc_get_u16(fc_draw_x(point,0))==97);
    }
    reject=focused_margin=0;
    fc_test_local_pilots(-1,-1);
}

int main(void) {
#ifdef FC_FULL_RESTORE
    fc_check_restore(1);
#else
    fc_check_restore(0);
#endif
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
    decal_capacity();
    terrain_changes();
    outside_model(PLAIN);
    outside_model(SHARED_FLAGS);
    outside_model(RIG);
    outside_model(REFLECTION);
    outside_model(FAN);
    deck();
    /* The edge of this small map leaves capacity for an extra fan. */
    fc_set_u32(CAMERA+PC_VIEW_EYE,0);
    margin_effects(0,427);
    margin_effects(0,256);
    margin_effects(1,214);
    margin_effects(1,128);
    for (unsigned slot=0;slot<2;slot++) {
        original=1;
        focused(slot,0,640);
        original=0;
        focused(slot,0,640);
        focused(slot,128,896);
        focused(slot,214,1067);
    }
    fc_wide_close();
    assert(!fc_game_readable(FC_DRAW_SCRATCH,1));
    fc_game_storage_end();
    return 0;
}
