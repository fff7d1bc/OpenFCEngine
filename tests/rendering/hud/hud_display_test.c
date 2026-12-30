/* Synthetic PC font, radio, radar and Assault score table. No mission files. */
#include "player_slots.h"
#include "core/play_session.h"
#include "maps/custom.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include <string.h>
#include "platform/records.h"
#include "rendering/rewrite_draw_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/player/player_state.h"
#include "rendering/opengl/wide.h"

typedef struct { int32_t z,x; } FcRadarPoint;
FcRadarPoint fc_radar_map(int32_t z,int32_t x);
void fc_reset_hud(void);
void fc_register_font(uint32_t resource);
void fc_select_hud_font(void);
void fc_results_board(void);
int32_t fc_check_text_width(uint32_t key);
void fc_check_draw_text(uint32_t key,int32_t x,int32_t y,uint16_t ink);
void fc_check_update_radio(int present);
void fc_check_draw_radio(uint32_t camera);
void fc_check_draw_tactical(uint32_t actor,uint32_t center);
void fc_check_draw_radar(uint32_t actor,uint32_t position,uint32_t direction);
#include "rendering/hud/rewrite_radio_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "platform/rewrite_display_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "ui/local_play.h"
#include <assert.h>

enum {
    RESOURCE=0x500000, FONT=0x500100, GLYPHS=FONT+64, IMAGE=FONT+256,
    SESSION=0x500300, ACTOR=0x500400, PLAYER=0x500600, CAPTAIN=0x500a00,
    BRIEF=0x500c00, CACHE=0x500f00, LABELS=0x501000, TITLE=0x501100,
    PACKETS=0x502000, RESULTS=0x4996d4
};
static unsigned requests,allocations,visits,tag_count,footer_setups;
static int tags[8];
void fc_wide_hud_next(int side) {
    assert(tag_count<8);
    tags[tag_count++]=side;
}
uint32_t fc_stream_speech_key(void) { return 81; }
uint32_t fc_stream_radio_frame(void) { return 123; }
uint32_t fc_stream_palette(void) { return 456; }
void fc_sound_event(uint32_t event,uint32_t actor) {
    assert(event==7 && !actor);
    requests++;
}
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(bytes==200 && kind==3);
    allocations++;
    return CACHE;
}
void fc_session_pa_result(void) { visits++; }

/* A live local match on a stock map. Only the first board frame needs
   to choose a label for the primary action. */
FcInputVisit fc_current_input(void) {
    return (FcInputVisit){.active=true,.live=true,.started=true};
}
int fc_custom_active(void) {
    footer_setups++;
    return 0;
}

/* Same bounds as the 14 by 16 synthetic grid in mission_data_test.
   All cells refer to one section. Trace each selected tile and corner. */
enum { GRID=0x508000, SECTIONS=0x508500, TILES=0x508600, POINT=0x508f00 };
static unsigned sections,faces;
void fc_terrain_section_effects(uint32_t section) {
    assert(section==TILES);
    sections++;
}
void fc_tactical_material(uint32_t packet,uint32_t section,uint32_t command,uint32_t tile,
                          const uint16_t xy[8]) {
    const uint16_t triangle[]={0,0,20,0,0,20},quad[]={0,0,20,0,20,20,0,20};
    assert(packet==PACKETS+faces*FC_DRAW_PACKET_BYTES && fc_get_u32(packet)==1024);
    assert(section==TILES && tile<256);
    /* The leading triangle never reads a fourth vertex. The next quad
       supplies a fourth pair, preserved across the following triangle. */
    if (!faces) assert(tile==168 && !command && !memcmp(xy,triangle,sizeof triangle));
    if (faces==1) assert(tile==168 && command==32768 && !memcmp(xy,quad,sizeof quad));
    if (faces==2) assert(tile==168 && !command && !memcmp(xy,triangle,sizeof triangle)
                          && !xy[6] && xy[7]==20);
    faces++;
}
int fc_wide_running(void) { return 0; }
int fc_wide_fan_room(uint32_t cap) { (void)cap; assert(0); return 0; }

static void radar(unsigned shifted) {
    fc_set_u32(PC_TERRAIN_GRID,GRID);
    fc_set_u32(GRID+4,14);
    fc_set_u32(GRID+8,16);
    fc_set_u32(PC_TERRAIN_SECTIONS,SECTIONS);
    fc_set_u32(SECTIONS,TILES);
    for (unsigned i=0;i<256;i++) fc_set_u16(TILES+972+2*i,i==168 ? 3 : 1);
    fc_set_u32(TILES+1488+4,32768);
    fc_set_u8(0x48c7c8+1,(4<<3)|7); /* The map ignores the low direction bits. */
    fc_set_u32(0x4a3ae8,shifted ? 0xa0000 : 0x80000);
    fc_set_u32(0x4a3aec,shifted ? 0x140000 : 0x120000);
    fc_set_u32(0x4a3af0,shifted ? 0xc0000 : 0x80000);
    /* The far X edge adds the Z origin even when the origins differ. */
    fc_set_u32(0x4a3af4,shifted ? 0x180000 : 0x160000);
    fc_set_u32(0x4a3af8,353862);
    fc_set_u32(0x4a3afc,shifted ? 294894 : 252774);
    FcRadarPoint marker=fc_radar_map(0xe0000,0x120000);
    assert(marker.z==(shifted ? 22 : 32) && marker.x==(shifted ? 27 : 39));
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u32(POINT,0x180000);
    fc_set_u32(POINT+8,0xe0000);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u8(PC_SPLIT,1);
    sections=faces=0;
    fc_check_draw_tactical(ACTOR,POINT);
    assert(fc_get_u32(POINT)==(shifted ? 0x16c000u : 0x14c000u));
    assert(fc_get_u32(POINT+8)==0xe0000);
    assert(sections==6 && faces==17*26+8);
    uint32_t panel=PACKETS+faces*FC_DRAW_PACKET_BYTES;
    assert(fc_get_u32(FC_DRAW_CURSOR)==panel+FC_DRAW_PACKET_BYTES);
    assert(fc_get_u8(panel+FC_DRAW_COMMAND)==0x3d);
    assert(fc_get_u16(fc_draw_x(panel,0))==(shifted ? 38 : 60));
    assert(fc_get_u16(fc_draw_y(panel,0))==(shifted ? 86 : 90));
    assert(fc_get_u16(fc_draw_x(panel,1))==20);
    assert(fc_get_u16(fc_draw_y(panel,1))==(shifted ? 26 : 22));

    /* Only the last slot enables the map. Its high style bits do not
       select the palette, and its two halfwords store Z before X. */
    enum { TRACKER=0x509000 };
    fc_set_u32(PLAYER+768,TRACKER);
    fc_set_u8(PLAYER+784,1);
    fc_set_u32(TRACKER+164,(2u<<21)|5);
    fc_set_u8(TRACKER+175,0xa7);
    fc_set_u16(TRACKER+204,0xe0000>>9);
    fc_set_u16(TRACKER+206,0x120000>>9);
    fc_set_u32(0x50e380+7*4,0x76543200);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_check_draw_radar(ACTOR,POINT,POINT);
    uint32_t square=PACKETS+5*FC_DRAW_PACKET_BYTES;
    assert(fc_get_u32(FC_DRAW_CURSOR)==square+FC_DRAW_PACKET_BYTES);
    assert(fc_get_u8(square+FC_DRAW_COMMAND)==0x35 && fc_get_u32(square+FC_DRAW_COLOUR)==0x76543200);
    assert(fc_get_u16(fc_draw_x(square,0))==2*marker.z+6);
    assert(fc_get_u16(fc_draw_y(square,0))==2*marker.x+6);
    fc_set_u8(PLAYER+784,0);
    fc_set_u32(PLAYER+768,0);
}


static void font(void) {
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u32(PC_DISPLAY_REQUEST,4);
    fc_set_u8(PC_DISPLAY_RGB565,1);
    fc_reset_hud();
    fc_set_u32(POINT,65);
    fc_check_draw_text(POINT,1,2,0);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS && !fc_check_text_width(POINT));
    fc_set_u32(RESOURCE,FONT);
    fc_set_u16(FONT+10,2);
    fc_set_u32(FONT+20,GLYPHS-FONT);
    fc_set_u32(FONT+28,IMAGE-FONT);
    fc_set_u8(IMAGE,0x44);
    fc_set_u8(GLYPHS,'A');
    fc_set_u8(GLYPHS+8,12);
    fc_set_u8(GLYPHS+11,'A');
    fc_set_u8(GLYPHS+11+8,7);
    fc_set_u8(GLYPHS+11+9,255);
    fc_register_font(RESOURCE);
    fc_select_hud_font();
    /* The later duplicate wins. A control byte changes the second ink. */
    fc_set_u32(POINT,0x410c41);
    assert(fc_check_text_width(POINT)==14);
    fc_check_draw_text(POINT,20,10,8);
    uint32_t second=PACKETS+FC_DRAW_PACKET_BYTES;
    assert(fc_get_u32(FC_DRAW_CURSOR)==second+FC_DRAW_PACKET_BYTES);
    assert(fc_get_u16(fc_draw_x(PACKETS,0))==39 && fc_get_u16(fc_draw_x(second,0))==46);
    assert(fc_get_u32(second+FC_DRAW_PALETTE)+6*32==fc_get_u32(PACKETS+FC_DRAW_PALETTE));
    assert(fc_get_u32(second+FC_DRAW_PIXELS)==IMAGE+16);
}

static void radio(void) {
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u32(PC_PENDING_SOUND,7);
    fc_check_update_radio(1);
    assert(requests==1 && !fc_get_u32(PC_PENDING_SOUND));
    assert(fc_get_u32(PC_RADIO_FRAME)==123 && fc_get_u32(PC_RADIO_STREAM)==81);
    assert(tags[0]==1 && !tags[1]);
    for (unsigned i=0;i<4;i++) {
        uint32_t p=PACKETS+i*FC_DRAW_PACKET_BYTES;
        assert(fc_get_u32(p+FC_DRAW_PALETTE)==456 && fc_get_u32(p+FC_DRAW_PIXELS)==123);
        assert(fc_get_u8(p+FC_DRAW_UV)==64*i && fc_get_u8(p+FC_DRAW_UV+2)==63);
        assert(fc_get_u16(fc_draw_y(p,0))==380+24*i);
    }
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    /* A world screen can own the portrait even with a zero low byte. */
    fc_set_u32(0x511c10,256);
    fc_check_draw_radio(0);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS);
    fc_set_u32(0x511c10,0);
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_set_u8(PC_SPLIT,1);
    fc_check_draw_radio(0);
    fc_check_draw_radio(1);
    assert(tag_count==6 && tags[2]==2 && !tags[3] && tags[4]==-2 && !tags[5]);
    assert(fc_get_u8(PACKETS+FC_DRAW_UV+2)==32);
    uint32_t right=PACKETS+4*FC_DRAW_PACKET_BYTES;
    assert(fc_get_u8(right+FC_DRAW_UV)==32 && fc_get_u8(right+FC_DRAW_UV+2)==31);
    assert(fc_get_u32(FC_DRAW_CURSOR)==PACKETS+8*FC_DRAW_PACKET_BYTES);
}

static void results(void) {
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u8(PC_SPLIT,0);
    fc_set_u32(FC_LOCAL_ROLE,UINT32_MAX);
    fc_set_u32(PC_PHASE,FC_PHASE_BOARD);
    fc_test_set_player(0,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u32(PLAYER+72,1);
    fc_set_u32(PLAYER+PC_PLAYER_MAP_STATE,1);
    fc_set_u32(PC_CAPTAIN_ACTOR,CAPTAIN);
    fc_set_u32(CAPTAIN+PC_ACTOR_CAPTAIN_STATE,BRIEF);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(SESSION+PC_SESSION_RESULT_A,1);
    fc_set_u32(SESSION+PC_SESSION_RESULT_B,0);
    fc_set_u32(SESSION+PC_SESSION_LEVEL,2);
    fc_set_u32(0x4871c4,LABELS);
    for (unsigned i=0;i<25;i++) fc_set_u32(LABELS+4*i,TITLE);
    memcpy(fc_game_pointer(TITLE),"LEVEL 00",9);
    static const uint32_t columns[]={0x4871c8,0x4871e0,0x4871f0,0x487200,0x487210,0x487228};
    for (unsigned i=0;i<6;i++) fc_set_u8(columns[i],27);
    fc_set_u8(columns[3],64);
    fc_set_u8(columns[3]+1,27);
    fc_set_u16(PLAYER,42);
    fc_set_u16(BRIEF+40,19);
    fc_results_board();
    assert(visits==1 && allocations==1 && fc_get_u32(RESULTS)==CACHE);
    assert(footer_setups==1);
    assert(fc_get_u32(CACHE)==1 && fc_get_u32(CACHE+4)==5 && !fc_get_u32(CACHE+8));
    assert(fc_get_u32(CACHE+12)==42 && fc_get_u32(CACHE+16)==19);
    assert(fc_get_u32(SESSION+PC_SESSION_LEVEL)==3 && !strcmp(fc_game_pointer(TITLE),"LEVEL 03"));
    assert(fc_get_u32(PC_PHASE)==FC_PHASE_BOARD);
    fc_set_u16(PLAYER,31);
    fc_set_u32(PLAYER+PC_PLAYER_MAP_STATE,0);
    fc_results_board();
    assert(visits==2 && allocations==1 && fc_get_u32(SESSION+PC_SESSION_LEVEL)==3);
    assert(footer_setups==1);
    assert(fc_get_u32(CACHE+12)==42 && fc_get_u32(PC_PHASE)==FC_PHASE_RELOAD);
}

int main(void) {
    assert(fc_game_storage_begin());
    font();
    radio();
    radar(0);
    radar(1);
    results();
    fc_game_storage_end();
    return 0;
}
