/* Moving platforms and traffic can change the player's path without
   input. Check what happens when the contact callbacks change the world. */
#include "record_setup.h"
#include "gameplay/player/player_ground.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/physics/player_contact.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "gameplay/combat/damage.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include <assert.h>

enum {
    RIDER=TEST_RECORD(0x5000), PILOT=TEST_RECORD(0x6000), BOX=TEST_RECORD(0x7000), VEHICLE=TEST_RECORD(0x8000),
    OTHER=TEST_RECORD(0x9000), PEER=TEST_RECORD(0xa000), PEER_PILOT=TEST_RECORD(0xb000),
    BODY=PILOT+PC_PLAYER_COLLIDER, TRAFFIC=VEHICLE+PC_ACTOR_MODEL,
    PEER_BODY=PEER_PILOT+PC_PLAYER_COLLIDER
};
static unsigned events,queries;
uint32_t fc_model_overlap(uint32_t first,uint32_t second) {
    assert(first==BODY && (events==0||events==3));
    assert(second==(events?PEER_BODY:TRAFFIC));
    if (second==TRAFFIC) {
        fc_set_u32(VEHICLE+PC_ACTOR_FLAGS,0x400);
        fc_set_u32(VEHICLE+PC_ACTOR_ID,40);
        fc_set_u16(VEHICLE+PC_ACTOR_CONTACT_DAMAGE,5);
    }
    ++events;
    return 17;
}
void fc_player_hit(uint32_t player,uint32_t amount,uint32_t id) {
    assert(player==RIDER && (events==1||events==4));
    assert(amount==(events==1?5u:0u) && id==(events==1?40u:8u));
    /* The next queued vehicle has been replaced. The second player
       still needs a contact test after this stale entry is skipped. */
    fc_set_u32(OTHER+PC_ACTOR_ID,77);
    fc_set_u32(PC_PLAYER_COUNT,2);
    ++events;
}
void fc_queue_contact(uint32_t player,uint32_t other,uint32_t hits,uint32_t flags) {
    assert(player==RIDER && (events==2||events==5));
    assert(hits==17 && flags==0 && other==(events==2?TRAFFIC:PEER_BODY));
    ++events;
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    assert((unsigned)target==73 && message.method==15 && message.actor==VEHICLE);
    ++queries;
    return queries==3?FC_SUPPORT_UNSAMPLED:0;
}
static void body(uint32_t shape) {
    fc_set_u16(shape+PC_SHAPE_RADIUS,256);
    fc_set_u16(shape+PC_SHAPE_HEIGHT,192);
}
static void traffic(void) {
    fc_set_u32(RIDER+PC_ACTOR_PLAYER,PILOT);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u32(PC_PLAYER_ACTORS+4,PEER);
    fc_set_u32(PEER+PC_ACTOR_PLAYER,PEER_PILOT);
    fc_set_u32(PEER+PC_ACTOR_ID,8);
    body(BODY);
    body(TRAFFIC);
    body(PEER_BODY);
    assert(fc_player_contacts(RIDER)==0 && !events);
    uint32_t ring=pc_contact_ring(0);
    fc_set_u8(ring,2);
    for (unsigned i=0;i<2;i++) {
        uint32_t entry=pc_contact_entry(ring,i),actor=i?OTHER:VEHICLE;
        fc_set_u32(entry+PC_CONTACT_ACTOR,actor);
        fc_set_u32(entry+PC_CONTACT_ID,33+i);
        fc_set_u32(actor+PC_ACTOR_ID,33+i);
    }
    assert(fc_player_contacts(RIDER)==2 && events==6);
}
static void moving_platform(void) {
    fc_set_u32(VEHICLE+PC_ACTOR_METHOD,73);
    fc_set_u32(VEHICLE+PC_ACTOR_X,175);
    fc_set_u32(RIDER+PC_ACTOR_X,500);
    fc_carry_player(RIDER,VEHICLE);
    assert(fc_get_u32(RIDER+PC_ACTOR_X)==500 && queries==1);
    fc_set_u32(VEHICLE+PC_ACTOR_X,125);
    fc_carry_player(RIDER,VEHICLE);
    assert(fc_get_u32(RIDER+PC_ACTOR_X)==450 && queries==2);
    /* A support that returns the sentinel needs a second query. */
    fc_carry_player(RIDER,VEHICLE);
    assert(queries==4);
    fc_carry_player(RIDER,0);
    assert(!fc_get_u32(RIDER+PC_ACTOR_SUPPORT) && queries==4);
}
static void movement(void) {
    fc_set_u32(PILOT+PC_PLAYER_BOX,BOX);
    uint32_t shape=BOX+PC_BOX_FIRST;
    fc_player_stance(RIDER,1);
    assert(fc_get_u16(shape+PC_BOX_CENTER+2)==229 && fc_get_u16(shape+PC_BOX_EXTENT+2)==179);
    fc_player_stance(RIDER,0);
    assert(fc_get_u16(shape+PC_BOX_CENTER+2)==319 && fc_get_u16(shape+PC_BOX_EXTENT+2)==269);
    uint32_t normal[]={0,65536,0},velocity[]={-123456u,234,345};
    fc_project_hover_velocity(normal,velocity);
    assert(velocity[0]==-123456u && velocity[1]==0 && velocity[2]==345);
    fc_set_u32(0x4a3ae8,0);
    fc_set_u32(0x4a3aec,24000);
    fc_set_u32(0x4a3af0,0);
    fc_set_u32(0x4a3af4,12000);
    fc_set_u32(RIDER+PC_ACTOR_X,0);
    fc_set_u32(RIDER+PC_ACTOR_Z,24000);
    fc_clamp_to_map(RIDER+PC_ACTOR_X);
    assert(fc_get_u32(RIDER+PC_ACTOR_X)==2048 && fc_get_u32(RIDER+PC_ACTOR_Z)==21952);
}
int main(void) {
    assert(fc_test_world_begin());
    traffic();
    moving_platform();
    movement();
    fc_game_storage_end();
    return 0;
}
