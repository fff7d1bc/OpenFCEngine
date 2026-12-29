/* Actor selection governs simulation, proximity sound and periodic
   scripts. Only the roster and the two gameplay centers participate. */
#include "player_slots.h"
#include "active_slots.h"
#include "record_setup.h"
#include "gameplay/actors/active_roster.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "audio/game_audio.h"
#include "platform/records.h"
#include <assert.h>

enum {
    SESSION=TEST_RECORD(0x5000), FIRST=TEST_RECORD(0x6000), SECOND=TEST_RECORD(0x6200),
    A=TEST_RECORD(0x7000), B=TEST_RECORD(0x7200), PROGRAM=TEST_RECORD(0x8000)
};
static uint32_t target,event_number,started,stopped,moved,expected_count;
static int shorten;

int fc_add_actor_sound(uint32_t event,uint32_t owner,uint32_t x,uint32_t z) {
    (void)x; (void)z;
    assert(event==7 && owner==1);
    ++started;
    return 17;
}
void fc_stop_actor_sound(int index) {
    assert(index==17);
    ++stopped;
}
void fc_move_actor_sound(int index,uint32_t x,uint32_t z) {
    assert(index==17 && x==0x21000 && !z);
    if (shorten) fc_set_u32(A+PC_ACTOR_NEXT,0);
    ++moved;
}
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t actor) {
    assert(program==PROGRAM && initial==UINT32_MAX && !target);
    assert(fc_test_active_count()==expected_count);
    target=actor;
    event_number=event;
    return 0;
}

static void candidate(uint32_t actor,uint32_t id,uint32_t x) {
    fc_set_u32(actor+PC_ACTOR_ID,id);
    fc_set_u32(actor+PC_ACTOR_X,x);
    fc_set_u32(actor+PC_ACTOR_FLAGS,FC_ACTOR_PERIODIC);
    fc_set_u32(actor+PC_ACTOR_EVENT_SCRIPT,PROGRAM);
}
static void select_at(uint32_t clock,enum FcSelectionView view,uint32_t count,uint32_t chosen) {
    expected_count=count;
    target=0;
    fc_set_u32(PC_MISSION_CLOCK,clock);
    fc_select_roster(view);
    assert(fc_test_active_count()==count && target==chosen);
}

int main(void) {
    assert(fc_test_world_begin());
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(SESSION+PC_SESSION_PLAYERS,2);
    fc_test_set_player(0,FIRST);
    fc_test_set_player(1,SECOND);
    fc_set_u32(SECOND+PC_ACTOR_X,0x21000);
    fc_set_u32(PC_ACTOR_HEAD,A);
    fc_set_u32(A+PC_ACTOR_NEXT,B);
    fc_set_u8(PROGRAM,1);
    candidate(A,1,0x21000);
    candidate(B,2,0x10000);
    fc_set_u8(A+PC_ACTOR_CHANNEL,7);
    fc_set_u16(B+PC_ACTOR_HEALTH,0xffff);

    /* A is exactly at player two, but both are near player one. B wins. */
    select_at(0,FC_TWO_CENTERS,2,B);
    assert(started==1 && event_number==1 && fc_test_active_limit()==254);
    assert(fc_test_active_slot(0)==A && fc_test_active_slot(1)==B);
    select_at(299,FC_TWO_CENTERS,2,0);
    assert(moved==1);
    fc_set_u32(PC_ACTIVATION_CENTER,SECOND);
    select_at(300,FC_ONE_CENTER,2,A);
    assert(moved==2 && !event_number && fc_test_active_limit()==300);
    fc_set_u32(PC_ACTIVATION_CENTER,0);
    shorten=1;
    select_at(600,FC_TWO_CENTERS,1,A);
    assert(moved==3);

    fc_set_u32(A+PC_ACTOR_X,FC_SELECTION_RADIUS);
    select_at(900,FC_ONE_CENTER,0,0);
    assert(stopped==1 && !(fc_get_u32(A+PC_ACTOR_FLAGS)&FC_ACTOR_CHANNEL_ACTIVE));
    fc_set_u8(PROGRAM,0);
    /* A guide replaces both centers even with a second player in range. */
    fc_set_u32(PC_ACTIVATION_CENTER,FIRST);
    select_at(1200,FC_TWO_CENTERS,0,0);
    assert(started==1);
    fc_set_u32(PC_ACTIVATION_CENTER,0);
    select_at(1500,FC_TWO_CENTERS,1,0);
    assert(started==2);
    fc_game_storage_end();
    return 0;
}
