/* Mutable live records expose ordering between scripts, proxy updates,
   partner damage and each new recipient of an area blast. */
#include <assert.h>
#include <string.h>
#include "gameplay/combat/damage.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/player/vitals.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/view/native_view.h"

enum {
    ACTOR=0x10000, PROXY=0x10200, STATE=0x10400, SESSION=0x10800,
    SOURCE=0x11000, PARTNER=0x11200, OTHER_PROXY=0x11400, OTHER_STATE=0x11600,
    ORIGINAL=0x12000, REPLACEMENT=0x12200, SCRIPT=33
};
FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint8_t bytes[0x520000];
static unsigned injury,shakes,script,effects,lookup,dispatch;
static uint32_t center[3];
static uint16_t health(uint32_t actor) { return fc_get_u16(actor+PC_ACTOR_HEALTH); }

uint32_t fc_find_actor_by_id(uint32_t id) {
    ++lookup;
    assert(id==101);
    return SOURCE;
}

void fc_refresh_injury(uint32_t actor,int32_t previous) {
    ++injury;
    assert(actor==ACTOR && previous==100);
    /* Packet writes the dirty bit after this callback. */
    assert(!(fc_get_u32(ACTOR+PC_ACTOR_FLAGS)&FC_ACTOR_HIT));
    fc_set_u32(ACTOR+PC_ACTOR_FLAGS,0x10);
    fc_set_u32(ACTOR+PC_ACTOR_HIT_SCRIPT,SCRIPT);
    fc_set_u16(ACTOR+PC_ACTOR_HEALTH,UINT16_MAX);
}

uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t id,uint32_t owner) {
    assert(owner==ACTOR && (fc_get_u32(owner+PC_ACTOR_FLAGS)&FC_ACTOR_HIT));
    ++script;
    if (program==SCRIPT) {
        assert(id==7 && event==1);
    } else {
        assert(program==SCRIPT+1 && id==9 && event==0 && health(ACTOR)==100);
        assert(fc_get_u32(PROXY+PC_ACTOR_FLAGS)&FC_ACTOR_HIT);
        assert(health(PARTNER)==100);
        fc_set_u32(PC_PLAYER_ACTORS+4,PARTNER);
    }
    return 0;
}

void fc_start_impact_effect(uint32_t actor) {
    ++effects;
    assert(actor==ACTOR && fc_get_u16(STATE+PC_PLAYER_EFFECT_TIME)==600);
    fc_set_u8(actor+PC_ACTOR_DAMAGE_KIND,2);
    fc_set_u32(SOURCE+PC_ACTOR_ID,999);
}

void fc_shake_view(uint32_t actor,uint32_t impulse) {
    ++shakes;
    assert(actor==PARTNER && impulse==512 && health(PARTNER)==90 && health(OTHER_PROXY)==90);
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    assert(target==FC_ACTOR_ANIMATED && message.method==FC_HIT_PACKET);
    const FcDamagePacket *hit=message.packet;
    assert(hit->source==SOURCE && hit->id==0xc009 && hit->flags==1);
    if (!dispatch++) {
        assert(message.actor==ACTOR && hit->amount==75);
        fc_set_u32(PC_ACTIVE_COUNT,0);
        fc_set_u32(PC_ACTIVE_SLOTS+4,REPLACEMENT);
        fc_set_u16(SOURCE+PC_ACTOR_NUMBER,123);
        center[0]=0x10000;
    } else {
        assert(dispatch==2 && message.actor==REPLACEMENT && hit->amount==50);
    }
    return 0;
}
static void setup(void) {
    memset(bytes,0,sizeof bytes);
    injury=shakes=script=effects=lookup=dispatch=0;
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(PC_PLAYER_ACTORS,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_PROXY,PROXY);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,STATE);
    fc_set_u32(PARTNER+PC_ACTOR_PROXY,OTHER_PROXY);
    fc_set_u32(PARTNER+PC_ACTOR_PLAYER,OTHER_STATE);
    fc_set_u8(OTHER_STATE+PC_PLAYER_INDEX,1);
    fc_set_u16(ACTOR+PC_ACTOR_HEALTH,100);
    fc_set_u16(ACTOR+PC_ACTOR_MAX_HEALTH,100);
    fc_set_u16(PARTNER+PC_ACTOR_HEALTH,100);
    fc_set_u16(PARTNER+PC_ACTOR_MAX_HEALTH,100);
    fc_set_u32(SOURCE+PC_ACTOR_ID,101);
    fc_set_u16(SOURCE+PC_ACTOR_NUMBER,0xc009);
}

int main(void) {
    for (unsigned i=0;i<sizeof bytes/65536;i++)
        fc_record_pages[i]=(FcRecordPage){bytes+i*65536,sizeof bytes-i*65536};

    setup();
    FcDamagePacket packet={.amount=10,.id=0x8007,.source=SOURCE};
    fc_set_u8(ACTOR+PC_ACTOR_BANDS,1);
    assert(fc_actor_packet(ACTOR,&packet)==10 && injury==1 && script==1);
    assert(fc_get_u32(ACTOR+PC_ACTOR_FLAGS)==(FC_ACTOR_HIT|0x10));
    setup();
    packet.amount=UINT16_MAX;
    assert(fc_actor_packet(ACTOR,&packet)==UINT16_MAX && health(ACTOR)==101);
    FcActorImpact impact={.id=0x8007,.source=SOURCE,.amount=UINT16_MAX,.kind=16};
    fc_actor_contact(fc_impact_message(ACTOR,&impact,0));
    assert(health(ACTOR)==101 && !fc_get_u8(ACTOR+PC_ACTOR_DAMAGE_KIND));
    impact.amount=102;
    fc_actor_contact(fc_impact_message(ACTOR,&impact,0));
    assert(health(ACTOR)==UINT16_MAX && fc_get_u32(ACTOR+PC_ACTOR_KILLER)==(FC_IMPACT_ID_TAG|101));
    assert(fc_get_u8(ACTOR+PC_ACTOR_DAMAGE_KIND)==128 && !effects);

    setup();
    fc_set_u16(SOURCE+PC_ACTOR_CONTACT_DAMAGE,101);
    fc_set_u8(ACTOR+PC_ACTOR_DAMAGE_KIND,0x5c);
    fc_actor_contact(fc_actor_message(FC_HIT_CONTACT,ACTOR,SOURCE,0));
    assert(health(ACTOR)==UINT16_MAX && fc_get_u32(ACTOR+PC_ACTOR_KILLER)==101);
    assert(fc_get_u8(ACTOR+PC_ACTOR_DAMAGE_KIND)==12);

    setup();
    fc_set_u32(PC_PLAYER_COUNT,2);
    fc_set_u16(STATE+PC_PLAYER_PROTECTION,1);
    fc_set_u32(ACTOR+PC_ACTOR_HIT_SCRIPT,SCRIPT+1);
    impact.amount=10;
    fc_player_contact(fc_impact_message(ACTOR,&impact,0));
    assert(lookup==1 && effects==1 && script==1 && shakes==1);
    assert(fc_get_u8(ACTOR+PC_ACTOR_DAMAGE_KIND)==130 && !injury);
    assert(fc_get_u16(OTHER_STATE+PC_PLAYER_IMPACT)==450);

    setup();
    fc_set_u32(PC_ACTIVE_COUNT,2);
    fc_set_u32(PC_ACTIVE_SLOTS,ACTOR);
    fc_set_u32(PC_ACTIVE_SLOTS+4,ORIGINAL);
    fc_set_u32(ACTOR+PC_ACTOR_ID,1);
    fc_set_u32(ACTOR+PC_ACTOR_METHOD,FC_ACTOR_ANIMATED);
    fc_set_u32(ACTOR+PC_ACTOR_X,0x10000);
    fc_set_u32(REPLACEMENT+PC_ACTOR_ID,2);
    fc_set_u32(REPLACEMENT+PC_ACTOR_METHOD,FC_ACTOR_ANIMATED);
    fc_set_u32(REPLACEMENT+PC_ACTOR_X,0x30000);
    fc_ring_damage(center,100,0x40000,0x10000,SOURCE,0);
    assert(dispatch==2);
    return 0;
}
