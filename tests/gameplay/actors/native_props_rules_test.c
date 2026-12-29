/* A four-frame prop with no countdown or reflection. Use the same
   authored rate and script argument, then compare the frame clocks. */
#include "record_setup.h"
#include "prop_queries.h"
#include "gameplay/actors/rewrite_props.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/opengl/wide.h"
#include "rendering/view/rewrite_view_layout.h"
#include "audio/game_audio.h"
#include "resources/game_pool.h"
#include <assert.h>
#include <stdio.h>

enum {
    DEF=TEST_RECORD(1), MODEL=TEST_RECORD(0x100), BOXES=TEST_RECORD(0x200),
    GRID=TEST_RECORD(0x300), AUDIO=TEST_RECORD(0x400), VIEW=TEST_RECORD(0x600),
    PROP=TEST_RECORD(0x900), ADDED=TEST_RECORD(0xa00), WRECK=TEST_RECORD(0xb00),
    POSE=TEST_RECORD(0xc00), POOL=12, NUMBER=42
};

static unsigned requests,draws,released;
uint32_t fc_pool_take(uint32_t pool) {
    assert(pool==POOL && requests<3);
    return ((uint32_t[]){PROP,0,WRECK})[requests++];
}
void fc_pool_return(uint32_t pool,uint32_t prop) {
    assert(pool==POOL && prop==PROP && !fc_get_u32(ADDED+PC_PROP_NEXT));
    released++;
}
int fc_wide_model(uint32_t instance,const void *attributes,uint32_t groups) {
    assert(instance==PROP && !*(const uint32_t *)attributes && groups==1);
    draws++;
    return 0;
}
int fc_add_actor_sound(uint32_t event,uint32_t owner,uint32_t x,uint32_t z) {
    assert(event==7 && owner==(0x40000000|NUMBER) && x==0 && z==0);
    return 12;
}
void fc_move_actor_sound(int index,uint32_t x,uint32_t z) {
    (void)index; (void)x; (void)z;
    assert(0);
}
int fc_actor_sound_priority(int voice) {
    assert(voice==12);
    fc_set_u8(AUDIO+10,(uint8_t)-3);
    return 256; /* Only the low byte determines priority. */
}
void fc_stop_actor_sound(int voice) {
    if (voice==-3) {
        assert(fc_get_u8(PROP+PC_PROP_VOICE_SLOT)==255);
        return;
    }
    /* Under pressure, stopping the sound changes the incoming link. */
    assert(voice==12 && fc_get_u32(GRID)==PROP && fc_get_u32(AUDIO)==UINT32_MAX);
    fc_set_u32(ADDED+PC_PROP_NEXT,PROP);
    fc_set_u32(GRID,ADDED);
}

static void animation_example(void) {
    fc_set_u32(PC_PROP_GRID,GRID);
    fc_set_u32(PC_PROP_POOL,POOL);
    fc_set_u32(PC_PROP_COLUMNS,5);
    fc_set_u32(PC_PROP_ROWS,5);
    fc_set_u32(PC_PROP_AUDIO,AUDIO);
    fc_set_u32(AUDIO,UINT32_MAX);
    fc_set_u32(VIEW+pc_view_tile_offset(0,0),0xffff);
    fc_set_u32(MODEL+PC_MODEL_FEATURES,4);
    fc_set_u32(MODEL+PC_MODEL_BOXES,BOXES);
    fc_set_u16(DEF,NUMBER);
    fc_set_u8(DEF+22,7);
    fc_set_u8(DEF+28,(uint8_t)-99);
    fc_set_u8(DEF+29,FC_PROP_HAS_SOUND);
    fc_set_u8(DEF+30,1);
    for (unsigned i=0;i<3;i++) fc_set_u8(DEF+31+i,64);
    assert(fc_create_mission_prop(DEF,MODEL) && fc_get_u32(GRID)==PROP);
    fc_set_u32(PC_MISSION_CLOCK,88);
    fc_update_props(0,0,VIEW);
    unsigned authored=fc_get_u8(PROP+PC_PROP_ANIM_TICKS);
    unsigned initial=fc_get_u16(PROP+PC_SHAPE_FRAME);
    fc_edit_prop(NUMBER,FC_PROP_ANIMATION_RATE,1);
    fc_update_props(0,0,VIEW);
    unsigned scripted=fc_get_u8(PROP+PC_PROP_ANIM_TICKS);
    unsigned changed=fc_get_u16(PROP+PC_SHAPE_FRAME);
    assert(draws==2 && authored==255 && scripted==44 && initial==0 && changed==2);
    printf("Rate 1 at creation gives %u ticks per frame. Command %u with value 1 "
           "stores the low byte of %u (%u ticks). At tick 88 the two loops "
           "show frames %u and %u.\n",
           authored,(unsigned)FC_PROP_ANIMATION_RATE,(unsigned)FC_PROP_HZ,scripted,initial,changed);
}

static void reclaim_for_wreck(void) {
    assert(fc_get_u16(AUDIO+8)==900);
    fc_update_prop_voices(901);
    assert(fc_get_u32(AUDIO)==UINT32_MAX);
    fc_update_props(0,0,VIEW);
    assert(fc_get_u16(AUDIO+8)==300);
    fc_edit_prop(NUMBER,FC_PROP_LIFETIME,1);
    fc_set_u32(PC_MISSION_CLOCK,3000);
    for (unsigned i=0;i<3;i++) fc_set_u32(POSE+16*i,65536);
    assert(fc_test_create_prop(DEF,MODEL,18000,POSE));
    assert(requests==3 && released==1 && fc_get_u32(GRID)==WRECK);
    assert(fc_get_u32(WRECK+PC_PROP_NEXT)==ADDED && fc_get_u32(WRECK+PC_PROP_DEADLINE)==21000);
    assert(fc_get_u8(WRECK+PC_PROP_SOUND)==0 && fc_get_u16(WRECK+PC_PROP_NUMBER)==NUMBER);
}

int main(void) {
    assert(fc_test_world_begin());
    animation_example();
    reclaim_for_wreck();
    fc_game_storage_end();
}
