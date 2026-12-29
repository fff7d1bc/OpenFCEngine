/* Support registration, lift reversals, moving surfaces and video tiles.
   Keep the byte positions independent of the production field aliases. */
#include "player_slots.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/platforms.h"
#include "terrain_queries.h"
#include "platform/records.h"
#include <assert.h>
#include <stdlib.h>

enum {
    ACTOR=0x10000, OTHER=0x11000, THIRD=0x12000, MODEL=0x13000,
    BOXES=0x14000, REQUEST=0x15000, DEF=0x16000, PACKETS=0x17000,
    SUPPORT_COUNT=0x4a3020, SUPPORT_LIST=0x4a39c8, CURSOR=0x511dc0,
    FRAME=0x50e8ec, CAMERA=0x18000
};
static uint32_t memory[0x520000/4];
FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static unsigned stops,arrivals,uv,draws;

uint32_t fc_common_actor_method(FcActorMessage message) {
    assert(message.actor==ACTOR);
    if (message.method==2) {
        fc_set_u32(REQUEST+8,DEF);
        fc_set_u32(ACTOR+40,MODEL);
    }
    return 17;
}

static uint32_t ground(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(point[0]==fc_get_u32(ACTOR+80) && point[2]==fc_get_u32(ACTOR+88) && !normal && !material && !support);
    return 3000;
}

static uint32_t ranked(const volatile uint32_t point[3],int32_t rank) {
    assert(point[0]==fc_get_u32(ACTOR+80) && point[2]==fc_get_u32(ACTOR+88) && rank==-1);
    return 100;
}

void fc_stop_actor_sound(int index) {
    assert(index==-9);
    ++stops;
    fc_set_u32(ACTOR+36,fc_get_u32(ACTOR+36)|0x2000);
    if (fc_get_u8(ACTOR+33)==0 && stops==1) fc_set_u8(ACTOR+164,51);
}
void fc_sound_point(uint32_t event,uint32_t x,uint32_t z) {
    assert(event==(arrivals?52u:51u));
    assert(x==fc_get_u32(ACTOR+80) && z==fc_get_u32(ACTOR+88));
    ++arrivals;
}

static void supports(void) {
    fc_register_support(ACTOR,3);
    fc_register_support(OTHER,5);
    fc_set_u32(SUPPORT_LIST+20,0xab123400);
    fc_register_support(THIRD,7);
    fc_unregister_support(OTHER);
    assert(fc_get_u32(SUPPORT_COUNT)==2 && fc_get_u32(SUPPORT_LIST+8)==THIRD);
    assert(fc_get_u32(SUPPORT_LIST+12)==0xab123407);
    fc_unregister_support(OTHER);
    assert(fc_get_u32(SUPPORT_COUNT)==2);
    fc_unregister_support(THIRD);
    assert(fc_get_u32(SUPPORT_LIST+8)==0 && fc_get_u32(SUPPORT_LIST+12)==0xab123407);
    fc_unregister_support(ACTOR);
    assert(!fc_get_u32(SUPPORT_COUNT));
    fc_set_u32(SUPPORT_COUNT,24);
    fc_register_support(OTHER,11);
    assert(fc_get_u32(SUPPORT_COUNT)==24 && !fc_get_u32(SUPPORT_LIST+192));
    fc_set_u32(SUPPORT_COUNT,0);
}

static void platform(void) {
    memset(fc_game_pointer(ACTOR),0,288);
    fc_set_u32(MODEL+52,BOXES);
    fc_set_u8(DEF+36,3);
    fc_set_u8(DEF+37,4);
    fc_set_u8(DEF+39,19);
    fc_set_u32(DEF+44,1000);
    fc_set_u32(DEF+48,30000);
    fc_set_u8(ACTOR+33,7);
    assert(!fc_moving_platform_method(fc_actor_message(2,ACTOR,REQUEST,0)));
    assert(fc_get_u32(ACTOR+84)==100 && fc_get_u32(ACTOR+188)==1100);
    assert(fc_get_u32(SUPPORT_COUNT)==1 && !fc_get_u8(ACTOR+33));
    fc_set_u16(ACTOR+12,80+256);
    assert(fc_get_u32(ACTOR+96)==100);
    fc_set_u32(ACTOR+96,123); /* Detect an unwanted center refresh. */
    /* Starting with zero elapsed time still enables the sound loop. */
    assert(!fc_moving_platform_method(fc_actor_message(6,ACTOR,0,0)));
    assert(fc_get_u8(ACTOR+33)==7 && fc_get_u32(ACTOR+96)==123 && !fc_get_u8(ACTOR+12));
    assert(!fc_moving_platform_method(fc_actor_message(6,ACTOR,11,0)));
    assert(fc_get_u32(ACTOR+84)==1100 && fc_get_u32(ACTOR+96)==1100 && !stops);
    fc_set_u32(ACTOR+36,0x400000);
    fc_set_u8(ACTOR+34,-9);
    assert(!fc_moving_platform_method(fc_actor_message(6,ACTOR,8,0)));
    assert(stops==1 && arrivals==1 && fc_get_u32(ACTOR+36)==0x2000);
    assert(fc_moving_platform_method(fc_actor_message(5,ACTOR,0,0))==17);
    assert(!fc_get_u32(SUPPORT_COUNT));
}

static void lift(void) {
    memset(fc_game_pointer(ACTOR),0,288);
    memset(fc_game_pointer(DEF),0,80);
    fc_set_u8(DEF+36,2);
    fc_set_u8(DEF+37,1);
    fc_set_u16(DEF+38,-8);
    fc_set_u16(DEF+40,8);
    fc_set_u16(DEF+50,600);
    fc_set_u16(DEF+52,300);
    fc_set_u8(DEF+57,19);
    fc_set_u8(DEF+58,52);
    fc_set_u8(ACTOR+33,9);
    assert(!fc_moving_support_method(fc_actor_message(2,ACTOR,REQUEST,0)));
    assert(fc_get_u32(ACTOR+84)==2872 && fc_get_u32(ACTOR+164)==3128);
    assert(fc_get_u8(SUPPORT_LIST+4)==19 && fc_get_u32(ACTOR+96)==2872);
    fc_set_u32(ACTOR+96,123);
    fc_set_u16(ACTOR+12,83);
    fc_set_u16(ACTOR+14,82);
    assert(!fc_moving_support_method(fc_actor_message(6,ACTOR,8,0)));
    assert(fc_get_u32(ACTOR+96)==123 && !fc_get_u8(ACTOR+12) && fc_get_u32(ACTOR+192)==UINT32_MAX);
    fc_set_u16(ACTOR+12,83+256);
    fc_set_u32(ACTOR+36,0x400000);
    fc_set_u8(ACTOR+34,-9);
    assert(!fc_moving_support_method(fc_actor_message(6,ACTOR,8,0)));
    assert(fc_get_u32(ACTOR+96)==3128 && fc_get_u32(ACTOR+84)==3128 && !fc_get_u8(ACTOR+202));
    assert(fc_get_u8(ACTOR+201)==1 && fc_get_u8(ACTOR+203)==2);
    assert(stops==2 && arrivals==2 && fc_get_u32(ACTOR+36)==0x2000);
    assert(!fc_moving_support_method(fc_actor_message(5,ACTOR,0,0)));
    assert(!fc_get_u32(SUPPORT_COUNT));
}

uint8_t fc_check_draw_actor(uint32_t actor,uint8_t groups);
void fc_set_model_uv(uint32_t u,uint32_t v) {
    if (!uv) assert(u==8 && v==7);
    else assert(!u && !v);
    ++uv;
}
int fc_wide_model(uint32_t instance,const void *attributes,uint32_t groups) {
    assert(instance==ACTOR+40 && attributes==fc_game_pointer(ACTOR+36) && groups==19);
    ++draws;
    fc_set_u8(ACTOR+146,draws==1?0:8);
    fc_set_u8(ACTOR+147,0);
    return 0x103;
}
uint32_t fc_stream_palette(void) { return 61; }

static void screens(void) {
    fc_set_u8(ACTOR+146,8);
    fc_set_u8(ACTOR+147,7);
    assert(fc_check_draw_actor(ACTOR,19)==3 && uv==1);
    assert(fc_check_draw_actor(ACTOR,19)==3 && uv==2);
    fc_set_u8(ACTOR+160,1);
    fc_set_u8(ACTOR+161,1);
    fc_set_u16(ACTOR+162,4);
    fc_set_u32(0x511f48,CAMERA);
    memset(fc_game_pointer(ACTOR+44),0,48);
    for (unsigned i=0;i<3;i++) {
        fc_set_u32(CAMERA+40+16*i,65536);
        fc_set_u32(ACTOR+44+16*i,65536);
    }
    fc_set_u32(ACTOR+88,65536);
    memset(fc_game_pointer(ACTOR+168),0,120);
    for (unsigned i=0;i<15;i++) fc_set_u16(ACTOR+168+8*i,i);
    fc_set_u16(ACTOR+172,(uint16_t)-4096); /* Clip only the first tile. */
    fc_set_u32(FRAME,31);
    fc_set_u32(CURSOR,PACKETS);
    assert(fc_video_surface_method(fc_actor_message(3,ACTOR,0,0))==1);
    assert(fc_get_u32(CURSOR)==PACKETS+7*56);
    assert(fc_get_u32(PACKETS+16)==61 && fc_get_u32(PACKETS+20)==31);
    uint32_t center=(960u<<16)+1280;
    assert(fc_get_u32(PACKETS+40)==center+1 && fc_get_u32(PACKETS+44)==center+2);
    assert(fc_get_u32(PACKETS+48)==center+5 && fc_get_u32(PACKETS+52)==center+4);
    assert(fc_get_u8(PACKETS+6*56+10)==255);
    fc_test_set_player(0,OTHER);
    fc_test_set_player(1,THIRD);
    fc_set_u32(OTHER+172,OTHER);
    fc_set_u32(THIRD+172,THIRD);
    fc_set_u8(ACTOR+160,2);
    fc_set_u8(ACTOR+161,1);
    fc_set_u16(ACTOR+12,75+10*256);
    fc_set_u16(ACTOR+14,76+35*256);
    fc_set_u32(ACTOR+164,0);
    fc_set_u8(ACTOR+169,0xe0);
    assert(!fc_map_marker_method(fc_actor_message(6,ACTOR,0,0)));
    assert(fc_get_u32(OTHER+768)==ACTOR && fc_get_u32(THIRD+768)==ACTOR);
    assert(fc_get_u32(ACTOR+164)==16 && fc_get_u8(ACTOR+169)==0xe3);
    fc_set_u32(THIRD+768,OTHER);
    assert(!fc_map_marker_method(fc_actor_message(5,ACTOR,0,0)));
    assert(!fc_get_u32(OTHER+768) && fc_get_u32(THIRD+768)==OTHER);
}

int main(void) {
    for (unsigned i=0;i<sizeof memory/65536;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t *)memory+65536*i,sizeof memory-65536*i};
    fc_test_terrain(ground,ranked,NULL,NULL);
    supports();
    platform();
    lift();
    screens();
    return 0;
}
