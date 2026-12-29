/* A contact can change the next query and replace the handler for the
   reply. Neither change may alter the volume test for the current pair. */
#include "active_slots.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "platform/records.h"
#include "gameplay/weapons/impact.h"
#include <assert.h>
#include <stdio.h>
#include "contact_boxes.h"

enum { FIRST=0x10100, SECOND=0x10300, QUERY=0x800000, FORCE_GRID=0x100 };
static uint8_t arena[65536],world[65536],roster[65536],game[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x4a]={world,sizeof world},[0x50]={roster,sizeof roster},
    [0x51]={game,sizeof game}
};
static unsigned calls;
static uint32_t first_hit,reply;
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    switch (++calls) {
    case 1:
        assert(target==FC_ACTOR_AIMING && message.method==10);
        assert(message.actor==FIRST && message.argument==SECOND);
        fc_set_u32(SECOND+PC_ACTOR_FLAGS,0);
        break;
    case 2:
        assert(target==FC_ACTOR_AIMING && message.method==11);
        assert(message.actor==FIRST && message.argument==SECOND && message.extra==0x60001000);
        first_hit=message.extra;
        fc_set_u32(SECOND+PC_ACTOR_METHOD,FC_ACTOR_RIG);
        break;
    case 3:
        assert(target==FC_ACTOR_RIG && message.method==11);
        assert(message.actor==SECOND && message.argument==FIRST && message.extra==0x10006000);
        reply=message.extra;
        break;
    default:assert(0);
    }
    return 1;
}

static void pair(uint32_t actor,uint32_t slot,uint32_t flags) {
    fc_test_set_active_slot(slot,actor);
    fc_set_u32(actor+PC_ACTOR_ID,slot+1);
    fc_set_u32(actor+PC_ACTOR_METHOD,FC_ACTOR_AIMING);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags|QUERY|FORCE_GRID);
    fc_set_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS,48);
    fc_set_u16(actor+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT,4);
    fc_set_u16(actor+PC_ACTOR_MODEL+PC_SHAPE_RADIUS,4);
}

int main(void) {
    for (unsigned byte=0;byte<256;++byte)
        assert(fc_impact_damage_mask(byte)==2*(byte/16));
    fc_set_u32(PC_SESSION,0x12000);
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u32(PC_GRID_CELLS,0x13000);
    fc_test_set_active_count(2);
    pair(SECOND,0,0x200);
    pair(FIRST,1,0);
    contact_three_parts(FIRST+PC_ACTOR_MODEL,SECOND+PC_ACTOR_MODEL);
    fc_prepare_contacts();
    assert(calls==3 && fc_get_u8(0x13000)==2);
    printf("Parts 1 and 2 touch part 3. First actor sees %04x | %04x, second sees %04x | %04x.\n",
           (unsigned)(first_hit>>16),(unsigned)(first_hit&0xffff),(unsigned)(reply>>16),(unsigned)(reply&0xffff));
    return 0;
}
