/* A traffic hit can change the actor occupying the next physical slot. */
#include "player_slots.h"
#include "record_setup.h"
#include "terrain_queries.h"
#include "gameplay/physics/terrain_ray.h"
#include "player_movement.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "gameplay/combat/damage.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include <assert.h>

enum {
    RIDER=TEST_RECORD(0x5000), PILOT=TEST_RECORD(0x6000), VEHICLE=TEST_RECORD(0x8000),
    OTHER=TEST_RECORD(0x9000), PEER=TEST_RECORD(0xa000), PEER_PILOT=TEST_RECORD(0xb000),
    BODY=PILOT+PC_PLAYER_COLLIDER, TRAFFIC=VEHICLE+PC_ACTOR_MODEL,
    PEER_BODY=PEER_PILOT+PC_PLAYER_COLLIDER
};
static unsigned events,rays;
static void observe_hit(uint32_t player,uint32_t amount,uint32_t id) {
    assert(player==RIDER && events<2);
    assert(amount==(events?0u:5u) && id==(events?8u:33u));
    /* Replace the next actor with the same low halfword. This delivery
       also enables the second player outside the original slot count. */
    fc_set_u32(OTHER+PC_ACTOR_ID,34+65536);
    fc_set_u32(PC_PLAYER_COUNT,2);
    ++events;
}
static uint32_t wall_query(FcWallSelection *walls,const void *a,const void *b,void *hit) {
    (void)walls; (void)a; (void)b; (void)hit;
    ++rays;
    return 0;
}
static void body(uint32_t shape) {
    fc_set_u16(shape+PC_SHAPE_RADIUS,256);
    fc_set_u16(shape+PC_SHAPE_HEIGHT,192);
}
static void traffic(void) {
    fc_set_u32(RIDER+PC_ACTOR_PLAYER,PILOT);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_test_set_player(1,PEER);
    fc_set_u32(PEER+PC_ACTOR_PLAYER,PEER_PILOT);
    fc_set_u32(PEER+PC_ACTOR_ID,8);
    body(BODY);
    body(TRAFFIC);
    body(PEER_BODY);
    fc_set_u16(VEHICLE+PC_ACTOR_CONTACT_DAMAGE,5);
    fc_set_u32(TRAFFIC+PC_SHAPE_X,3584);
    fc_set_u32(TRAFFIC+PC_SHAPE_VOLUME_RADIUS,2048);
    fc_set_u32(RIDER+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS,2048);
    fc_set_u32(PC_MISSION_DELTA,8);
    assert(fc_resolve_player_contacts(RIDER)==0 && !events && rays==8);
    uint32_t ring=pc_contact_ring(0);
    fc_set_u8(ring,2);
    for (unsigned i=0;i<2;i++) {
        uint32_t entry=pc_contact_entry(ring,i),actor=i?OTHER:VEHICLE;
        fc_set_u32(entry+PC_CONTACT_ACTOR,actor);
        fc_set_u32(entry+PC_CONTACT_ID,33+i);
        fc_set_u32(actor+PC_ACTOR_ID,33+i);
    }
    assert(fc_resolve_player_contacts(RIDER)==2 && events==2 && rays==16);
    assert((int32_t)fc_get_u32(PILOT+PC_PLAYER_PUSH_X)==-8192);
}
int main(void) {
    fc_test_motion_hit(observe_hit);
    fc_test_terrain(NULL,NULL,NULL,wall_query);
    assert(fc_test_world_begin());
    traffic();
    fc_game_storage_end();
    return 0;
}
