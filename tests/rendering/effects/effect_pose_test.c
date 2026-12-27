/* Local vertex choices, inherited state and effect pose publication. */
#include "record_setup.h"
#include "rendering/effects/effect_pose.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "rendering/models/sockets.h"
#include "rendering/models/rewrite_model_layout.h"
#include "platform/records.h"
#include "math/native_rng.h"
#include <assert.h>

enum {
    DEF=TEST_RECORD(0x5000), PARENT=TEST_RECORD(0x5200), LINK=TEST_RECORD(0x5400), CONTEXT=TEST_RECORD(0x5600), POSE=TEST_RECORD(0x5800),
    MODEL=TEST_RECORD(0x5c00), ASSET=TEST_RECORD(0x5e00), FRAME=TEST_RECORD(0x6000), VERTICES=TEST_RECORD(0x6200),
    BOUNDS=TEST_RECORD(0x6800), SOCKETS=TEST_RECORD(0x6c00), EFFECT=TEST_RECORD(0x7000)
};

static void local_vertices(void) {
    uint32_t point[3];
    /* The asset-free origin is at byte 52. Writes and reads interleave. */
    fc_set_u32(MODEL+52,47);
    fc_local_socket(MODEL,0,1,fc_game_pointer(MODEL+56));
    assert(fc_get_u32(MODEL+64)==47);
    fc_set_u32(MODEL,ASSET);
    fc_set_u16(MODEL+PC_SHAPE_FRAME,1);
    fc_set_u32(ASSET+PC_MODEL_VERTICES,FRAME);
    fc_set_u32(FRAME+8,VERTICES);
    fc_set_u32(VERTICES,3);
    fc_set_u8(ASSET+PC_MODEL_SOCKET_INDICES+1,2);
    fc_set_u16(VERTICES+20,-15);
    fc_local_socket(MODEL,1,0,point);
    assert(point[0]==-240u && !point[1] && !point[2]);
    fc_set_u8(ASSET+PC_MODEL_SOCKET_INDICES+1,255);
    fc_local_socket(MODEL,1,0,point);
    assert(!point[0]);
    fc_set_u32(ASSET+PC_MODEL_BOXES,BOUNDS);
    fc_set_u16(BOUNDS+24,123);
    fc_local_socket(MODEL,255,0,point);
    assert(point[0]==123*16);

    FcRandomState expected=*fc_random_state();
    unsigned vertex=((fc_draw(&expected.stream[1]).value&4095)*3)>>12;
    fc_local_socket(MODEL,0,1,point);
    assert(point[0]==(vertex==2?-240u:0));
    fc_set_u32(ASSET+PC_MODEL_FEATURES,PC_MODEL_ARTICULATED);
    fc_set_u32(ASSET+PC_MODEL_SHADE,SOCKETS);
    fc_set_u32(SOCKETS,2);
    fc_set_u16(SOCKETS+20,7);
    fc_set_u16(SOCKETS+28,44);
    fc_local_socket(MODEL,1,1,point);
    assert(point[0]==7*16);
    fc_local_socket(MODEL,2,1,point);
    assert(!point[0]);
    assert(!memcmp(fc_random_state(),&expected,sizeof expected));
}

static void placements(void) {
    uint32_t pose[12];
    uint16_t width;
    uint8_t selector=77;
    fc_set_u8(DEF+50,8);
    fc_set_u16(PARENT+PC_FX_WIDTH,123);
    fc_set_u32(PARENT+PC_FX_POSE,19);
    fc_refresh_effect_pose(DEF,PARENT,0,0,fc_game_pointer(PARENT+PC_FX_POSE+4),
                           &width,&selector);
    for (unsigned i=1;i<=12;i++) assert(fc_get_u32(PARENT+PC_FX_POSE+4*i)==19);
    assert(width==123 && selector==77);
    fc_set_u8(DEF+50,0);
    fc_set_u8(DEF+30,255);
    fc_set_u8(PARENT+PC_FX_SELECTOR,2);
    fc_set_u8(CONTEXT+73,5);
    fc_set_u32(CONTEXT,512);
    fc_set_u32(CONTEXT+16,371);
    fc_refresh_effect_pose(DEF,PARENT,0,fc_game_pointer(CONTEXT),pose,&width,&selector);
    assert(width==32 && selector==2 && pose[9]==371 && pose[0]==65536);
    fc_set_u8(CONTEXT+73,32);
    fc_set_u8(CONTEXT+72,1);
    fc_set_u32(LINK+PC_FX_LINK_SOURCE,MODEL);
    fc_set_u16(LINK+60,800);
    fc_set_u32(MODEL+40,11);
    fc_set_u8(DEF+4,0x57);
    fc_set_u16(DEF+52,-2048);
    fc_refresh_effect_pose(DEF,PARENT,LINK,fc_game_pointer(CONTEXT),pose,&width,&selector);
    assert(width==400 && selector==1 && pose[9]==11+7*16);
    fc_refresh_effect_pose(DEF,0,0,0,pose,&width,&selector);
    assert(width==256 && selector==255 && !pose[9]);
    fc_set_u16(DEF+52,0);
    fc_refresh_effect_pose(DEF,0,0,0,pose,&width,&selector);
    assert(!width);

    fc_set_u8(DEF+4,0x5c);
    fc_set_u16(DEF+24,-6);
    fc_set_u16(DEF+26,-1024);
    fc_set_u16(DEF+28,10);
    fc_set_u16(DEF+60,-32);
    fc_set_u16(DEF+62,-2048);
    FcRandomState expected=*fc_random_state();
    for (unsigned i=0;i<4;i++) fc_draw(&expected.stream[0]);
    fc_refresh_effect_pose(DEF,0,0,0,pose,&width,&selector);
    assert(!memcmp(fc_random_state(),&expected,sizeof expected));
}

static void instance(void) {
    fc_set_u32(DEF+32,65536);
    fc_set_u32(DEF+PC_FX_DEF_DELAY,-65536);
    fc_set_u8(DEF+PC_FX_DEF_SUCCESSOR,1);
    fc_set_u16(DEF+PC_FX_DEF_PERIOD,4096);
    fc_init_effect(EFFECT,DEF);
    assert(!fc_get_u16(EFFECT+PC_FX_DELAY));
    assert(fc_get_u16(EFFECT+22)==300);
    assert(fc_get_u16(EFFECT+PC_FX_REPEAT_TIMER)==300);
    assert(fc_get_u32(EFFECT+PC_FX_POSE)==65536);
    fc_set_u32(POSE,65536);
    fc_set_u32(POSE+36,123);
    fc_set_u32(LINK+4,32768);
    fc_set_u32(LINK+40,100);
    assert(fc_effect_anchor(0,0,1,LINK,POSE)==POSE);
    uint32_t anchor=fc_effect_anchor(0,256,1,LINK,POSE);
    assert(anchor!=POSE && fc_get_u32(anchor)==32768);
    assert(fc_get_u32(anchor+36)==223);
    fc_set_u32(LINK+4,0);
    fc_set_u32(LINK+40,42);
    assert(fc_effect_anchor(LINK,256,0,0,POSE)==anchor);
    assert(fc_get_u32(anchor)==32768 && fc_get_u32(anchor+36)==165);
}

int main(void) {
    assert(fc_test_world_begin());
    for (unsigned i=0;i<1025;i++) fc_set_u16(0x48b8c8+2*i,i*32);
    for (unsigned i=0;i<3;i++) fc_set_u32(0x48c158+16*i,65536);
    fc_random_seed(1337);
    local_vertices();
    placements();
    instance();
    fc_game_storage_end();
    return 0;
}
