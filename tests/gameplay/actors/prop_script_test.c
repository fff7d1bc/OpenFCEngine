#include "record_setup.h"
#include <assert.h>
#include "gameplay/actors/native_props.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "platform/records.h"
#include "resources/game_pool.h"

enum { GRID=TEST_RECORD(0),FIRST=TEST_RECORD(0x1000),HEAD=TEST_RECORD(0x2000),MIDDLE=TEST_RECORD(0x3000),LAST=TEST_RECORD(0x4000) };
static uint32_t removed[2];
static unsigned count;
void fc_pool_return(uint32_t pool,uint32_t record) {
    assert(pool==42 && count<2);
    removed[count++]=record;
}

int main(void) {
    assert(fc_test_world_begin());
    fc_set_u32(PC_PROP_GRID,GRID);
    fc_set_u32(PC_PROP_POOL,42);
    fc_set_u32(PC_PROP_ROWS,2);
    fc_set_u32(PC_PROP_COLUMNS,3);
    fc_set_u32(GRID,FIRST);
    fc_set_u32(pc_prop_cell(GRID,5),HEAD);
    fc_set_u32(HEAD+PC_PROP_NEXT,MIDDLE);
    fc_set_u32(MIDDLE+PC_PROP_NEXT,LAST);
    fc_set_u16(FIRST+PC_PROP_NUMBER,81);
    fc_set_u16(HEAD+PC_PROP_NUMBER,77);
    fc_set_u16(MIDDLE+PC_PROP_NUMBER,81);
    fc_set_u16(LAST+PC_PROP_NUMBER,81);
    fc_set_u8(MIDDLE+PC_PROP_FLAGS,FC_PROP_SWING|FC_PROP_COUNTDOWN);
    fc_set_u32(PC_MISSION_CLOCK,512);
    fc_edit_prop(81,FC_PROP_LIFETIME,3);
    assert(fc_get_u32(MIDDLE+PC_PROP_DEADLINE)==1412);
    assert(fc_get_u8(MIDDLE+PC_PROP_FLAGS)==FC_PROP_COUNTDOWN);
    assert(!fc_get_u32(FIRST+PC_PROP_DEADLINE) && !fc_get_u32(LAST+PC_PROP_DEADLINE));
    fc_edit_prop(81,FC_PROP_LIFETIME,UINT32_MAX);
    assert(fc_get_u32(MIDDLE+PC_PROP_DEADLINE)==UINT32_MAX);
    fc_edit_prop(81,FC_PROP_VISIBILITY,0);
    fc_edit_prop(81,FC_PROP_ANIMATION_RATE,5);
    fc_edit_prop(81,FC_PROP_ANIMATION_RATE,0);
    assert(fc_get_u8(MIDDLE+PC_PROP_ANIM_TICKS)==60);
    assert(fc_get_u8(MIDDLE+PC_PROP_FLAGS)==(FC_PROP_COUNTDOWN|FC_PROP_PAUSED|FC_PROP_HIDDEN));
    fc_edit_prop(81,FC_PROP_VISIBILITY,1);
    fc_edit_prop(81,FC_PROP_ANIMATION_RATE,0u-2);
    assert(fc_get_u8(MIDDLE+PC_PROP_ANIM_TICKS)==106);
    assert(fc_get_u8(MIDDLE+PC_PROP_FLAGS)==FC_PROP_COUNTDOWN);
    fc_edit_prop(81,FC_PROP_LIFETIME,0);
    assert(count==1 && removed[0]==MIDDLE && fc_get_u32(HEAD+PC_PROP_NEXT)==LAST);
    fc_edit_prop(77,FC_PROP_LIFETIME,0);
    assert(count==2 && removed[1]==HEAD && fc_get_u32(pc_prop_cell(GRID,5))==LAST);
    fc_set_u32(PC_PROP_ROWS,0);
    fc_edit_prop(81,FC_PROP_LIFETIME,0);
    assert(count==2 && fc_get_u32(GRID)==FIRST);
    fc_game_storage_end();
    return 0;
}
