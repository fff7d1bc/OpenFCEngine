/* Synthetic CPYR frames, normal and protected entries, and lifetime
   handling in the same five-by-five grid used for rendering. */
#include "rendering/effects/sprites.h"
#include "rendering/effects/native_sprites.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/wide.h"
#include "platform/records.h"
#include "platform/rewrite_display_layout.h"
#include "resources/game_pool.h"
#include "core/startup/native_initial_geometry.h"
#include <assert.h>

enum { GRID=0x500000, VIS=0x500100, CAMERA=0x500400, PACKETS=0x500500, CELL=7 };
static unsigned lights;
static int display_margin,full;
int fc_wide_margin(void) { return display_margin; }
int fc_wide_packet_room(void) { return !full; }
uint32_t fc_wide_horizontal(uint32_t value) {
    if (!display_margin) return value;
    unsigned center=fc_projection_center(fc_get_u8(PC_SPLIT));
    return (uint32_t)((uint64_t)value*center/(center+display_margin));
}
uint8_t *fc_wide_model_columns(const uint8_t *clips,unsigned count,unsigned *margin) {
    (void)clips; (void)count; (void)margin;
    return NULL;
}
void fc_light_sprite(uint32_t node,uint32_t row,uint32_t column) {
    assert(node==fc_get_u32(GRID+4*CELL) && row==1 && column==2);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+FC_DRAW_PACKET_BYTES);
    lights++;
}
uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    (void)point; (void)rank;
    assert(0);
    return 0;
}
void fc_release_pyramid(void) { assert(0); }

static void upload(void) {
    uint32_t resource=fc_pool_alloc(0x20400,2),data=resource+48;
    fc_set_u32(resource,data);
    fc_set_u32(data+8,1);
    uint32_t definition=data+12;
    fc_set_u16(definition,7);
    fc_set_u8(definition+2,2);
    fc_set_u8(definition+3,64);
    for (unsigned i=0;i<2;i++) {
        uint32_t frame=definition+4+8*i;
        fc_set_u8(frame,40*i);
        fc_set_u8(frame+1,60*i);
        fc_set_u8(frame+4,32);
        fc_set_u8(frame+5,16);
        fc_set_u8(frame+6,i);
    }
    uint32_t palette=definition+20+8;
    fc_set_u32(palette,7);
    fc_set_u16(palette+4,0xffff);
    uint32_t pixels=palette+516+8;
    fc_set_u8(pixels,43);
    fc_set_u8(pixels+0x10000,57);
    fc_set_u8(PC_DISPLAY_RGB565,1);
    fc_load_pyramid(resource);
    uint32_t table=fc_get_u32(PC_SPRITE_ANIMATIONS);
    assert(fc_get_u32(table)==1 && fc_get_u8(table+4)==2 && fc_get_u8(table+5)==6);
    uint32_t frames=fc_get_u32(table+12);
    assert(fc_get_u8(frames+6)==128 && fc_get_u8(frames+14)==129);
    assert(fc_get_u16(fc_get_u32(table+8))==0xffff);
    assert(fc_get_u8(fc_get_u32(0x50e2d8))==43 && fc_get_u8(fc_get_u32(0x50e2dc))==57);
}

static FcSpriteTemplate sprite(int16_t interval,uint8_t flags) {
    return (FcSpriteTemplate){
        .position={0x38000,0,0x48000},.width=1024,.height=640,.floor=-3,
        .interval=interval,.flags=flags,.red=45,.green=33,.blue=9
    };
}

/* Move the camera across a fixed quad at packed depth 8192. Its center
   and first three corners contribute 8192, 8256, 8256 and 8128. */
static void check_decal(int x,int extra,uint32_t mask,unsigned expected) {
    uint32_t packet=extra?PACKETS+4*FC_DRAW_PACKET_BYTES:PACKETS;
    fc_set_u32(CAMERA,0x38000-16*x);
    fc_set_u32(FC_DRAW_CURSOR,packet);
    display_margin=extra;
    if (extra) fc_draw_margin_decals(2,1,mask);
    else fc_draw_sprites(0,0,VIS);
    display_margin=0;
    assert(fc_get_u32(FC_DRAW_CURSOR)==packet+expected*FC_DRAW_PACKET_BYTES);
    if (!expected) return;
    assert(fc_get_u32(packet)==7952 && fc_get_u8(packet+FC_DRAW_SLOT)==2);
    assert(fc_get_u32(packet+FC_DRAW_PIXELS)==fc_get_u32(PC_PYR_PAGE));
    assert(fc_get_u16(fc_draw_uv(packet,2))==0x0f1f);
    int right=2*fc_projection_center(fc_get_u8(PC_SPLIT));
    unsigned inside=0;
    for (unsigned i=0;i<4;i++) {
        int sx=(int16_t)fc_get_u16(fc_draw_x(packet,i));
        if (extra) assert(x<0?sx<0:sx>=right);
        inside+=sx>=-extra && sx<right+extra;
    }
    assert(inside && (extra || inside<4));
}

static void decals(void) {
    enum { TEMPLATE=0x500700, BITMAP=0x500800, SHEET=0x500900 };
    fc_set_u32(PC_SPRITE_BITMAPS,BITMAP);
    fc_set_u32(BITMAP,1);
    fc_set_u8(BITMAP+PC_SPRITE_BITMAP_HEADER+PC_SPRITE_BITMAP_BANK,2);
    fc_set_u8(BITMAP+PC_SPRITE_BITMAP_HEADER+PC_SPRITE_BITMAP_WIDTH,32);
    fc_set_u8(BITMAP+PC_SPRITE_BITMAP_HEADER+PC_SPRITE_BITMAP_HEIGHT,16);
    fc_set_u32(fc_draw_sheet_slot(2),SHEET);
    fc_set_u32(SHEET+PC_SPRITE_SHEET_PIXELS,fc_get_u32(PC_PYR_PAGE));
    fc_set_u32(TEMPLATE+PC_SPRITE_TEMPLATE_X,0x38000);
    fc_set_u32(TEMPLATE+PC_SPRITE_TEMPLATE_Z,0x48000);
    fc_set_u8(TEMPLATE+PC_SPRITE_TEMPLATE_FLOOR,-3);
    fc_set_u16(TEMPLATE+PC_SPRITE_TEMPLATE_ELEVATION,-256);
    fc_set_u16(TEMPLATE+PC_SPRITE_TEMPLATE_WIDTH,128);
    fc_set_u16(TEMPLATE+PC_SPRITE_TEMPLATE_HEIGHT,128);
    fc_insert_permanent_sprite(TEMPLATE);
    uint32_t sign=fc_get_u32(GRID+4*CELL);
    assert(sign);
    uint16_t mask=fc_get_u16(sign+PC_SPRITE_MASK);
    for (int side=-1;side<=1;side+=2) {
        check_decal(side*2560,0,mask,1); /* Crossing the old edge. */
        check_decal(side*2560,427,mask,0);
        check_decal(side*2688,0,mask,0); /* Only the corners miss. */
        check_decal(side*2688,256,mask,1);
        check_decal(side*2816,0,mask,0); /* The stock volume misses too. */
        check_decal(side*2816,427,mask,1);
        check_decal(side*2816,427,(uint16_t)~mask,0);
        check_decal(side*3328,256,mask,0); /* Visible only at 16:9. */
        check_decal(side*3328,427,mask,1);
        check_decal(side*3584,427,mask,0);
        fc_set_u8(PC_SPLIT,1);
        check_decal(side*1536,214,mask,1);
        fc_set_u8(PC_SPLIT,0);
    }
    full=1;
    check_decal(2816,427,mask,0);
    full=0;
    fc_set_u8(sign+PC_SPRITE_FLAGS,FC_SPRITE_PROTECTED);
    check_decal(2816,427,mask,0);
    fc_set_u8(sign+PC_SPRITE_FLAGS,0);
    /* A live temporary quad and a permanent billboard share the cell. */
    FcSpriteTemplate effect=sprite(30,0);
    effect.width=effect.height=128;
    effect.elevation=-256;
    FcSpriteSpawn flash=fc_spawn_sprite(7,effect);
    FcSpriteSpawn board=fc_spawn_sprite(7,sprite(-1,FC_SPRITE_BILLBOARD));
    assert(flash.node && board.node);
    check_decal(2816,427,mask,1);
    fc_remove_sprite(sign);
    check_decal(2816,427,mask,0);
    fc_remove_sprite(flash.node);
    fc_remove_sprite(board.node);
}

int main(void) {
    unsigned char *world=fc_game_storage_begin();
    assert(world && fc_arena_begin());
    fc_arena_reset();
    fc_geo_math(world);
    upload();
    uint32_t pool=fc_pool_create(4,PC_SPRITE_BYTES,2);
    fc_set_u32(PC_SPRITE_POOL,pool);
    fc_set_u32(PC_SPRITE_GRID,GRID);
    fc_set_u32(PC_SPRITE_STRIDE,5);
    fc_set_u32(PC_SPRITE_ROWS,5);
    fc_set_u32(VIS+PC_VIEW_TILE_BYTES*CELL,65535);
    fc_set_u32(PC_VIEW,CAMERA);
    fc_set_u32(CAMERA,0x38000);
    fc_set_u32(CAMERA+8,0x28000);
    for (unsigned i=0;i<3;i++) fc_set_u32(CAMERA+PC_VIEW_MATRIX+16*i,65536);

    FcSpriteSpawn missing=fc_spawn_sprite(9,sprite(30,0x14));
    assert(!missing.node && !missing.duration);
    FcSpriteSpawn flame=fc_spawn_sprite(7,sprite(30,0x14));
    assert(flame.node && flame.duration==60 && fc_get_u16(flame.node+PC_SPRITE_CELL)==CELL);
    fc_set_u32(PC_SPRITE_CLOCK,30);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_draw_sprites(0,0,VIS);
    assert(lights==1 && fc_get_u8(PACKETS+FC_DRAW_SLOT)==12);
    assert(fc_get_u32(PACKETS+FC_DRAW_PIXELS)==fc_get_u32(0x50e2dc));
    assert(fc_get_u8(fc_draw_uv(PACKETS,0))==40 && fc_get_u8(fc_draw_uv(PACKETS,2))==71);
    assert(fc_get_u8(fc_draw_uv(PACKETS,2)+1)==75);
    assert(fc_get_u8(PACKETS+FC_DRAW_COLOUR+1)==45);

    FcSpriteSpawn tail=fc_spawn_sprite(7,sprite(-1,4));
    assert(fc_get_u32(flame.node+PC_SPRITE_NEXT)==tail.node);
    FcSpriteSpawn guard=fc_spawn_sprite(7,sprite(2,FC_SPRITE_PROTECTED|4));
    assert(fc_get_u32(guard.node+PC_SPRITE_NEXT)==flame.node);
    fc_set_u32(PC_SPRITE_CLOCK,60);
    fc_collect_sprites();
    assert(fc_get_u32(pool+12)==1); /* Protected head also hid the expired flame. */
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_draw_sprites(0,0,VIS);
    assert(lights==1 && fc_get_u32(FC_DRAW_CURSOR)==PACKETS+FC_DRAW_PACKET_BYTES);
    fc_remove_sprite(guard.node);
    fc_collect_sprites();
    assert(fc_get_u32(GRID+4*CELL)==tail.node && fc_get_u32(pool+12)==3);
    const uint32_t next[]={0x38000,0,0x68000};
    fc_place_sprite(tail.node,next,8192,4096,1024,0,0);
    assert(!fc_get_u32(GRID+4*CELL) && fc_get_u32(GRID+4*(CELL+1))==tail.node);
    assert(fc_get_u8(tail.node+PC_SPRITE_FLAGS)&FC_SPRITE_ROTATED);
    fc_remove_sprite(tail.node);
    decals();
    assert(fc_get_u32(pool+12)==4);
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
