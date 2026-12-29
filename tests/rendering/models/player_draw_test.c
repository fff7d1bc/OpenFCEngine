/* The scene emitters own projection and packet contents. Track their
   model, socket and lighting boundaries without starting a renderer. */
#include "player_slots.h"
#include <assert.h>
#include <stdio.h>
#include "platform/records.h"
#include "initial_world.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/physics/floor.h"
#include "math/native_rng.h"
#include "rendering/models/player_draw.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/shadow.h"
#include "rendering/opengl/wide.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
void fc_cast_model_shadow(uint32_t model);
void fc_draw_strokes(uint32_t strand,const void *eye);

void fc_check_draw_player_proxy(uint32_t proxy);

enum { CAMERA=0x10000,PROXY=0x10200,ACTOR=0x10300,PLAYER=0x10400,
       BODY=0x10900,CLIP=0x10a00,SHEET=0x10b00,SESSION=0x10c00,PEER=0x10d00,
       STRAND=0x11000,ROWS=0x11100,PATH=0x11200,PACKETS=0x12000 };
static uint8_t data[0x520000];
FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static unsigned random_calls,models,flashes,beacons,casts;
static uint32_t flash_frame,flash_depth,beacon_depth,uv;

int fc_wide_margin(void) {return 0;}
int fc_wide_running(void) {return 0;}
int fc_wide_fan_room(uint32_t cap) {(void)cap;return 1;}
uint32_t fc_random_primary(void) {
    random_calls++;
    return flash_frame;
}
void fc_set_model_uv(uint32_t u,uint32_t v) {uv=u|(v<<8);}
int fc_wide_model(uint32_t model,const void *attributes,uint32_t groups) {
    static const uint32_t expected[]={ACTOR+0x28,PROXY+0x28,PLAYER+0x178,PLAYER+0x1c4,PLAYER+0x210};
    static const unsigned masks[]={3,5,1,1,1};
    unsigned i=models++%5;
    assert(model==expected[i] && groups==masks[i]);
    assert(attributes==fc_game_pointer((i?PROXY:ACTOR)+0x24));
    assert(uv==(i==4?0:0x3412));
    return 1;
}
void fc_model_socket(uint32_t model,uint32_t slot,void *out) {
    int beacon=model==PLAYER+0x210;
    if (!beacon) assert(model==PLAYER+0x178 && !slot);
    uint32_t position[]={0,0,beacon?beacon_depth:flash_depth};
    memcpy(out,position,sizeof position);
}
void fc_light_emit(enum fc_light_kind kind,struct fc_light_position point,int radius,uint32_t color) {
    assert(!radius && !point.x && !point.y);
    if (kind==FC_LIGHT_FLASH) {
        assert((uint32_t)point.z==flash_depth && color==0x7f7f7f00);
        flashes++;
    } else {
        assert(kind==FC_LIGHT_BEACON && (uint32_t)point.z==beacon_depth);
        beacons++;
    }
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(point==fc_game_pointer(PLAYER+40) && !normal && !material && support);
    *support=PEER;
    return 0;
}
void fc_shadow_cast(uint32_t model,const uint32_t world[5][3],
                    uint32_t floor,uint32_t support,uint32_t intensity) {
    assert(model==PLAYER && support==PEER && !floor && intensity==64);
    assert(world[4][0]==0 && world[4][2]==65536);
    casts++;
}

static void identity(uint32_t pose) {
    for (unsigned i=0;i<9;i++) fc_set_u32(pose+4*i,i%4?0:65536);
}

static void player(void) {
    fc_set_u32(PROXY+PC_PROXY_OWNER,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u16(ACTOR+0x92,0x3412);
    fc_set_u32(PLAYER+0x210,BODY);
    fc_set_u32(BODY+8,CLIP);
    fc_set_u8(CLIP+12,8);
    fc_set_u8(CLIP+13,3);
    fc_set_u32(fc_draw_sheet_slot(9),SHEET);
    fc_set_u32(SHEET+48,0x1290);
    fc_set_u32(SHEET+40,0x1300);
    fc_set_u32(SHEET+36,0x50000);
    fc_set_u32(PLAYER+0x178+0x1c,65536);

    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u16(PLAYER+PC_PLAYER_RESPAWN,1);
    fc_check_draw_player_proxy(PROXY);
    assert(!models && !random_calls);
    fc_set_u16(PLAYER+PC_PLAYER_RESPAWN,0);
    fc_set_u8(PLAYER+0x2fc,255);
    fc_check_draw_player_proxy(PROXY);
    assert(models==5 && !random_calls && !flashes && !uv);
    /* A clipped flash still selects its frame, even with no packet or light. */
    fc_set_u8(PLAYER+0x2fc,0);
    flash_frame=2;
    fc_set_u32(PC_FLASH_UV,UINT32_MAX);
    fc_check_draw_player_proxy(PROXY);
    assert(random_calls==1 && !flashes && fc_get_u32(FC_DRAW_CURSOR)==PACKETS);
    assert(fc_get_u32(PC_FLASH_UV)==fc_get_u32(PC_FLASH_FRAMES+4*flash_frame));

    flash_depth=65536;
    for (flash_frame=0;flash_frame<3;flash_frame++) {
        fc_set_u8(PC_SPLIT,flash_frame&1);
        fc_set_u32(FC_DRAW_CURSOR,PACKETS);
        fc_check_draw_player_proxy(PROXY);
        assert(random_calls==flash_frame+2 && flashes==flash_frame+1 && !beacons);
        assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+FC_DRAW_PACKET_BYTES);
        assert(fc_get_u32(PC_FLASH_UV)==fc_get_u32(PC_FLASH_FRAMES+flash_frame*4));
        assert(fc_get_u32(PACKETS)==3896 && fc_get_u32(PACKETS+4)==0x090205dc);
        assert(fc_get_u32(PACKETS+16)==0x5290 && fc_get_u32(PACKETS+20)==0x1300);
        assert(fc_get_u16(PACKETS+40)==(flash_frame&1?640:1280));
        assert(fc_get_u8(PACKETS+8)==fc_get_u8(PC_FLASH_UV));
        assert(fc_get_u8(PACKETS+9)==fc_get_u8(PC_FLASH_UV+3));
    }
    fc_set_u8(PLAYER+0x2fc,255);
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_set_u32(PC_SESSION,SESSION);
    fc_test_set_player(1,PEER);
    fc_set_u32(PC_PLAYER_SEPARATION,0x20000);
    fc_set_u32(ACTOR+PC_ACTOR_Z,65536);
    fc_set_u32(PEER+PC_ACTOR_X,16384);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_check_draw_player_proxy(PROXY);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+4*FC_DRAW_PACKET_BYTES);
    assert(fc_get_u8(PACKETS+4)==0x3c && fc_get_u8(PACKETS+60)==0x3b);
    fc_set_u32(SESSION+PC_SESSION_MODE,1);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_check_draw_player_proxy(PROXY);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS);
    beacon_depth=65536;
    fc_check_draw_player_proxy(PROXY);
    assert(beacons==2 && !uv && random_calls==4);
}

static void strokes(void) {
    const uint32_t eye[3]={0};
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u16(STRAND+12,1);
    fc_set_u32(STRAND+16,ROWS);
    fc_set_u32(ROWS,PATH);
    fc_set_u16(ROWS+8,101);
    fc_set_u32(ROWS+12,0x893412);
    for (unsigned i=0;i<=101;i++) {
        fc_set_u32(PATH+12*i,16*i);
        fc_set_u32(PATH+12*i+8,65536);
    }
    fc_set_u8(STRAND+15,64);
    fc_draw_strokes(STRAND,eye);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS);
    fc_set_u8(STRAND+15,0);
    fc_draw_strokes(STRAND,eye);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+101*FC_DRAW_PACKET_BYTES);
    assert(fc_get_u32(PACKETS+24)==0x89341200 && fc_get_u8(PACKETS+4)==0x32);
    assert(fc_get_u16(PACKETS+40)==1281 && fc_get_u16(PACKETS+44)==1281);
}

static void shade(void) {
    fc_set_u32(PLAYER,BODY);
    identity(PLAYER+4);
    fc_set_u32(PLAYER+48,65536);
    fc_set_u32(BODY+52,CLIP);
    fc_set_u16(CLIP+12,0);
    fc_set_u16(CLIP+14,128);
    fc_set_u16(CLIP+18,256);
    fc_set_u8(PLAYER+74,32);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_cast_model_shadow(PLAYER);
    assert(casts==1 && fc_get_u32(FC_DRAW_CURSOR)==PACKETS+8*FC_DRAW_PACKET_BYTES);
    assert(fc_get_u8(PACKETS+4)==0x5b && fc_get_u32(PACKETS+24)==0x404040ff);
}
int main(void) {
    for (unsigned i=0;i<sizeof data/65536;i++)
        fc_record_pages[i]=(FcRecordPage){data+65536*i,sizeof data-65536*i};
    fc_init_geometry(data+FC_WORLD_START);
    fc_set_u32(PC_VIEW,CAMERA);
    fc_set_u32(0x511f90,0);
    identity(CAMERA+PC_VIEW_MATRIX);
    player();
    strokes();
    shade();
    puts("PASS player meshes, cooperative arrow, beacons, flash UVs, thin strokes and support shadows");
    return 0;
}
