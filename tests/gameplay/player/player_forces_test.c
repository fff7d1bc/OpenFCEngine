/* Input, terrain and actors all contribute acceleration once per movement step. */
#include "record_setup.h"
#include "gameplay/player/player_forces.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_math.h"
#include "math/native_vector.h"
#include "math/normal_table.h"
#include "resources/native_lifetime.h"
#include "platform/records.h"
#include <assert.h>

enum { ACTOR=TEST_RECORD(0x5000), PILOT=TEST_RECORD(0x6000), OTHER=TEST_RECORD(0x7000), SESSION=TEST_RECORD(0x8000), ROOTS=TEST_RECORD(0x9000) };

static void plane(void) {
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PILOT);
    fc_set_u32(ACTOR+PC_MOTION_FACING_Z,65536);
    fc_set_u32(PILOT+PC_PLAYER_NORMAL_Y,65536);
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(PC_PLAYER_ACTORS+4,OTHER);
    fc_set_u32(OTHER+PC_ACTOR_Z,7500);

    uint32_t force[3]={5,0,9};
    fc_walk_force(ACTOR,1000,0,0,force);
    assert(!force[0] && !force[1] && force[2]==1000);
    assert(fc_get_u32(PC_PLAYER_SEPARATION)==7500);
    /* Ground material scales walking. Hover strafes still get full thrust. */
    fc_set_u8(PILOT+PC_PLAYER_SURFACE_FACTOR,3);
    fc_walk_force(ACTOR,1000,0,0,force);
    assert(force[2]==117);
    fc_set_u32(SESSION+PC_SESSION_MODE,1);
    fc_set_u32(OTHER+PC_ACTOR_Z,1);
    force[1]=27;
    fc_hover_force(ACTOR,1000,1,1,force);
    assert(force[0]==1000 && force[1]==27 && !force[2]);
    assert(fc_get_u32(PC_PLAYER_SEPARATION)==7500);
    fc_set_u8(ACTOR+PC_MOTION_MODE,11);
    fc_walk_force(ACTOR,0,0,0,force);
    assert(!force[0] && force[1]==27u-0x9800 && !force[2]);
}

static void traffic(void) {
    fc_set_u32(PC_NORM_TABLE,ROOTS);
    for (unsigned i=0;i<FC_ROOT_COUNT;i++) {
        uint32_t root=fc_root_q16(fc_reciprocal(i));
        fc_set_u16(ROOTS+2*i,fc_norm_table_entry(root,(int)fc_bit_index(root)-10));
    }
    uint32_t force[3]={0};
    assert(!fc_apply_player_push(ACTOR,force));
    fc_set_u8(PILOT+PC_PLAYER_SURFACE_FACTOR,0);
    fc_set_u32(PILOT+PC_PLAYER_PUSH_X,-8192u);
    fc_set_u32(PILOT+PC_PLAYER_VELOCITY_Z,24);
    assert(fc_apply_player_push(ACTOR,force));
    assert(force[0]==-8192u && !force[1] && !force[2]);
    assert(fc_get_u32(PILOT+PC_PLAYER_VELOCITY_Z)==21);
    assert(!fc_apply_player_push(ACTOR,force));
    /* Halve a negative shove twice, rounding down both times. */
    fc_set_u8(ACTOR+PC_MOTION_FLAGS,1);
    fc_set_u8(PILOT+PC_PLAYER_FORM,1);
    fc_set_u32(PILOT+PC_PLAYER_PUSH_Z,-5u);
    assert(fc_apply_player_push(ACTOR,force));
    assert(force[2]==-2u);
    assert(!fc_apply_player_push(ACTOR,force));
}
int main(void) {
    assert(fc_test_world_begin());
    plane();
    traffic();
    fc_game_storage_end();
    return 0;
}
