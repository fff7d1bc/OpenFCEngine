/* A short trail through creation, emission, dual-pass projection,
   stop, delayed floor retirement and release. */
#include "record_setup.h"
#include <assert.h>
#include "rendering/effects/ribbon.h"
#include "rendering/effects/native_ribbon.h"
#include "rendering/effects/rewrite_ribbon_layout.h"
#include "rendering/effects/record_pool.h"
#include "rendering/effects/sprites.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_pose.h"
#include "rendering/effects/native_effectsvc.h"
#include "rendering/effects/trail_layout.h"
#include "rendering/models/model_draw.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/wide.h"
#include "rendering/rewrite_draw_layout.h"
#include "gameplay/physics/floor.h"
#include "platform/records.h"
#include "resources/game_pool.h"

enum {
    OWNER=TEST_RECORD(0x5000), LINK=TEST_RECORD(0x5100), SOURCE=TEST_RECORD(0x5200), HANDLER=TEST_RECORD(0x5300),
    LEAVES=TEST_RECORD(0x6000), CAMERA=TEST_RECORD(0x7000), PACKETS=TEST_RECORD(0x8000), IMAGE=TEST_RECORD(0x9000)
};
static unsigned releases,notifications,births,updates,retired,tags;
static uint32_t ground;

uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(bytes==PC_LEAF_BYTES*PC_RIBBON_LEAVES && kind==1);
    return LEAVES;
}
void fc_pool_free(uint32_t block) {
    assert(block==(releases?OWNER:LEAVES));
    releases++;
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(point[2]==65536 && !normal && !material && !support);
    return ground;
}
void fc_model_socket(uint32_t model,uint32_t slot,void *out) {
    assert(model==SOURCE && slot==2);
    memcpy(out,fc_game_pointer(model+40),12);
}
uint32_t fc_prepare_effect(FcEffectMessage message) {assert(message.owner==OWNER);return 1;}
uint32_t fc_common_effect_method(FcEffectMessage message) {return message.method;}
uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message) {
    assert(handler==FC_FX_POINT && message.owner==OWNER);
    if (message.method==4) {
        assert(message.extra==1 && fc_get_u32(message.argument+8)==65536);
        notifications++;
    } else assert(message.method==2 || message.method==3);
    return 0;
}
void fc_spawn_ribbon_sprite(uint32_t leaf) {assert(leaf>=LEAVES);births++;}
void fc_update_ribbon_sprite(uint32_t leaf) {assert(leaf>=LEAVES);updates++;}
void fc_release_ribbon_sprite(uint32_t leaf) {assert(leaf>=LEAVES);retired++;}
int fc_wide_margin(void) {return 0;}
uint32_t fc_wide_horizontal(uint32_t value) {return value;}
uint8_t *fc_wide_model_columns(const uint8_t *clips,unsigned count,unsigned *margin) {
    (void)clips; (void)count; (void)margin;
    return NULL;
}
void fc_light_trail(uint32_t owner,struct fc_light_position position,uint32_t color,uint32_t first) {
    assert(owner==OWNER && position.z==65536 && color==0x62422000 && first==PACKETS);
    tags++;
}

static void start(void) {
    assert(fc_create_record_pool(OWNER+PC_RIBBON_POOL,PC_LEAF_BYTES,PC_RIBBON_LEAVES));
    assert(fc_effect_source_pose(OWNER)==OWNER+PC_FX_POSE);
    fc_set_u32(OWNER+PC_FX_ATTACHMENT,LINK);
    assert(fc_effect_source_pose(OWNER)==LINK+4);
    fc_set_u32(LINK+PC_FX_LINK_SOURCE,SOURCE);
    assert(fc_effect_source_pose(OWNER)==SOURCE+4);
    fc_set_u32(LINK+PC_FX_LINK_HANDLER,HANDLER);
    fc_set_u32(HANDLER+4,FC_FX_POINT);
    fc_set_u32(SOURCE+48,65536);
    fc_set_u32(PC_VIEW,CAMERA);
    for (unsigned i=0;i<3;i++) {
        fc_set_u32(CAMERA+PC_VIEW_MATRIX+16*i,65536);
        fc_set_u32(SOURCE+4+16*i,65536);
    }
    fc_set_u8(OWNER+PC_FX_SELECTOR,2);
    fc_set_u16(OWNER+PC_FX_WIDTH,64);
    fc_set_u8(OWNER+PC_RIBBON_RED,0x20);
    fc_set_u8(OWNER+PC_RIBBON_GREEN,0x42);
    fc_set_u8(OWNER+PC_RIBBON_BLUE,0x62);
    fc_set_u8(OWNER+PC_RIBBON_TEXTURE,255);
    fc_set_u16(OWNER+PC_RIBBON_FLAGS,FC_RIBBON_CHECK_FLOOR|FC_RIBBON_SPRITES|FC_RIBBON_MOVING);
    assert(fc_ribbon_effect((FcEffectMessage){.method=FC_FX_METHOD_START,.owner=OWNER})==1);
    assert(fc_get_u32(OWNER+PC_RIBBON_FIRST_LEAF)==LEAVES);
    assert(births==1 && notifications==1);

    /* A zero spacing cannot consume distance. The existing leaf ages. */
    fc_set_u32(SOURCE+40,4096);
    fc_update_ribbons(OWNER,75);
    assert(updates==1 && births==1 && fc_get_u8(LEAVES+PC_LEAF_FRAME)==2);
    assert(fc_get_u8(LEAVES+PC_LEAF_STAGE)==1);
    fc_set_u16(OWNER+PC_RIBBON_SPACING,128);
    fc_update_ribbons(OWNER,1);
    assert(notifications==3 && births==3 && updates==4);
}

static void draw(void) {
    const uint32_t eye[3]={0};
    uint16_t flags=fc_get_u16(OWNER+PC_RIBBON_FLAGS);
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u16(OWNER+PC_RIBBON_FLAGS,flags|FC_RIBBON_SPLIT);
    fc_draw_ribbons(OWNER,eye);
    assert(tags==1 && fc_get_u32(FC_DRAW_CURSOR)==PACKETS+6*FC_DRAW_PACKET_BYTES);
    assert(fc_get_u8(PACKETS+4)==0x5c && fc_get_u32(PACKETS+28)==0x62422000);
    assert(!fc_get_u32(PACKETS+24));

    fc_set_u16(OWNER+PC_RIBBON_FLAGS,flags);
    fc_set_u32(fc_draw_sheet_slot(2),IMAGE);
    fc_set_u32(IMAGE+40,TEST_RECORD(0x2000));
    for (int i=1;i<=2;i++) {
        uint32_t entry=pc_ribbon_material(i);
        fc_set_u32(entry+PC_RIBBON_SHEET,2);
        fc_set_u32(entry+PC_RIBBON_U,10*i);
        fc_set_u32(entry+PC_RIBBON_U_SIZE,3);
    }
    fc_set_u32(FC_DRAW_CURSOR,PACKETS);
    fc_set_u8(PC_SPLIT,1);
    fc_draw_ribbons(OWNER,eye);
    assert(tags==2 && fc_get_u32(FC_DRAW_CURSOR)==PACKETS+3*FC_DRAW_PACKET_BYTES);
    assert(fc_get_u8(PACKETS+4)==0xdc && fc_get_u32(PACKETS+20)==TEST_RECORD(0x2000));
    assert(fc_get_u8(PACKETS+8)==10 && fc_get_u8(PACKETS+10)==12);
    assert(fc_get_u8(PACKETS+2*FC_DRAW_PACKET_BYTES+8)==20);

    fc_set_u16(PC_TRAIL_X+2,67);
    uint32_t head=fc_get_u32(OWNER+PC_RIBBON_FIRST_LEAF);
    fc_set_u32(head+PC_LEAF_Z,0);
    fc_draw_ribbons(OWNER,eye);
    assert(tags==2 && fc_get_u16(PC_TRAIL_X+2)==67);
    fc_set_u32(head+PC_LEAF_Z,65536);
}

int main(void) {
    assert(fc_test_world_begin());
    start();
    draw();
    assert(fc_ribbon_effect((FcEffectMessage){.method=FC_FX_METHOD_STOP,.owner=OWNER})==1);
    ground=1;
    fc_update_ribbons(OWNER,1);
    assert(!retired && !(fc_get_u8(OWNER+PC_FX_FLAGS)&FC_FX_REMOVE));
    fc_update_ribbons(OWNER,1);
    assert(retired==3 && (fc_get_u8(OWNER+PC_FX_FLAGS)&FC_FX_REMOVE));
    assert(!fc_get_u32(OWNER+PC_RIBBON_FIRST_LEAF));
    assert(!fc_ribbon_effect((FcEffectMessage){.method=FC_FX_METHOD_RELEASE,.owner=OWNER}));
    assert(releases==2);
    fc_game_storage_end();
    return 0;
}
