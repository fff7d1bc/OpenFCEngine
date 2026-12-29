/* The list of expected destinations is independent of the dispatcher.
   The recorder checks borrowed payloads and the full result word. */
#include <assert.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/force_release.h"
#include "gameplay/actors/native_schedsvc.h"
#include <stddef.h>

_Static_assert(sizeof(FcFieldRelease)==8 && _Alignof(FcFieldRelease)==4 &&
               offsetof(FcFieldRelease,x)==0 && offsetof(FcFieldRelease,z)==4 &&
               FC_RELEASE_FREE==0 && FC_RELEASE_STOP==1 && FC_RELEASE_ONE==2 &&
               FC_RELEASE_STEP==3,
               "release limits shared with the actor scheduler");
_Static_assert(FC_ACTOR_LOST_PLAYER==30 && FC_ACTOR_LOST_PROXY==31,
               "handler pair installed when the last player is lost");
_Static_assert(FC_ACTOR_AIMING==3, "aiming handler");
_Static_assert(FC_ACTOR_ANIMATED==2 && FC_ACTOR_FLIGHT==4 && FC_ACTOR_RIG==13 &&
               FC_ACTOR_FORCE==17 && FC_ACTOR_TICK_METHOD==6 &&
               FC_ACTOR_DEATH_METHOD==4 && FC_PAIR_NEAREST_METHOD==13,
               "actor callbacks used by the scheduler");

/* The scheduler borrows these records only for synchronous dispatch. */
_Static_assert(sizeof(enum FcActorHandler)==4 && sizeof(FcActorMessage)==32 &&
               _Alignof(FcActorMessage)==8 && offsetof(FcActorMessage,method)==0 &&
               offsetof(FcActorMessage,actor)==4 && offsetof(FcActorMessage,argument)==8 &&
               offsetof(FcActorMessage,extra)==12 && offsetof(FcActorMessage,request)==16 &&
               offsetof(FcActorMessage,setup)==24,"actor message layout");
_Static_assert(sizeof(FcDamagePacket)==12 && _Alignof(FcDamagePacket)==4 &&
               offsetof(FcDamagePacket,id)==0 && offsetof(FcDamagePacket,source)==4 &&
               offsetof(FcDamagePacket,amount)==8 && offsetof(FcDamagePacket,flags)==10,
               "actor damage packet layout");
_Static_assert(sizeof(FcActorImpact)==12 && _Alignof(FcActorImpact)==4 &&
               offsetof(FcActorImpact,id)==0 && offsetof(FcActorImpact,source)==4 &&
               offsetof(FcActorImpact,amount)==8 &&
               offsetof(FcActorImpact,kind)==10,"actor impact layout");
_Static_assert(offsetof(FcActorSetup,references)==4 && offsetof(FcActorSetup,definition)==8,
               "initialization resources shared with actor methods");
_Static_assert(offsetof(FcActorRequest,target)==0 && offsetof(FcActorSetup,target)==0,
               "initialization request must begin with the handler");

uint32_t fc_check_delivery(enum FcActorHandler target,FcActorMessage message);
static FcActorMessage seen;
static unsigned visits;
static uint32_t record(unsigned target,FcActorMessage message) {
    ++visits;
    if (target==1 && message.method==0x1f00) {
        FcActorMessage other=fc_actor_message(6,0x10200,3,7);
        assert(fc_check_delivery(FC_ACTOR_SPLIT,other)==(0x80000000u|27));
        assert(seen.actor==other.actor && seen.extra==other.extra);
    }
    seen=message;
    return 0x80000000u|target;
}

#define CAPTURE(number,handler) \
    uint32_t record_##handler(FcActorMessage message) { return record(number,message); }
CAPTURE(1,fc_player_mech_method)
CAPTURE(2,fc_animated_actor_method)
CAPTURE(3,fc_aiming_component_method)
CAPTURE(4,fc_aircraft_method)
CAPTURE(5,fc_moving_support_method)
CAPTURE(6,fc_linked_model_method)
CAPTURE(7,fc_fixed_support_method)
CAPTURE(8,fc_class_13_method)
CAPTURE(9,fc_contact_trigger_method)
CAPTURE(10,fc_pickup_method)
CAPTURE(11,fc_single_part_owner_method)
CAPTURE(12,fc_moving_platform_method)
CAPTURE(13,fc_patrol_actor_method)
CAPTURE(14,fc_deployable_actor_method)
CAPTURE(15,fc_multi_part_owner_method)
CAPTURE(16,fc_teleport_method)
CAPTURE(17,fc_force_field_method)
CAPTURE(18,fc_supply_pad_method)
CAPTURE(19,fc_video_surface_method)
CAPTURE(20,fc_map_marker_method)
CAPTURE(21,fc_sky_captain_method)
CAPTURE(22,fc_activation_center_method)
CAPTURE(23,fc_player_proxy_method)
CAPTURE(24,fc_compound_part_method)
uint32_t record_fc_projectile_method(enum FcActorHandler target,FcActorMessage message) {
    assert(target==25 || target==27 || target==28);
    return record(target,message);
}
CAPTURE(26,fc_model_breakup_method)
CAPTURE(29,fc_remains_method)
CAPTURE(30,fc_lost_player_method)
CAPTURE(31,fc_lost_proxy_method)
#undef CAPTURE

int main(void) {
    const enum FcActorHandler targets[]={
        FC_ACTOR_PLAYER,FC_ACTOR_ANIMATED,FC_ACTOR_AIMING,
        FC_ACTOR_FLIGHT,FC_ACTOR_MOVING_SUPPORT,FC_ACTOR_LINKED_MODEL,
        FC_ACTOR_FIXED_SUPPORT,FC_ACTOR_CLASS_13,FC_ACTOR_TRIGGER,
        FC_ACTOR_PICKUP,FC_ACTOR_CARRIER,FC_ACTOR_PLATFORM,
        FC_ACTOR_RIG,FC_ACTOR_FIELD,FC_ACTOR_SQUAD,
        FC_ACTOR_TELEPORT,FC_ACTOR_FORCE,FC_ACTOR_SUPPLY_PAD,
        FC_ACTOR_VIDEO,FC_ACTOR_MARKER,FC_ACTOR_STRATEGIST,
        FC_ACTOR_ACTIVATION_CENTER,FC_ACTOR_PLAYER_PROXY,FC_ACTOR_COMPOUND_PART,
        FC_ACTOR_SHOT,FC_ACTOR_BREAKUP,FC_ACTOR_SPLIT,
        FC_ACTOR_MINE,FC_ACTOR_REMAINS,FC_ACTOR_LOST_PLAYER,
        FC_ACTOR_LOST_PROXY,
    };
    assert(sizeof targets/sizeof *targets==31);
    unsigned count=0;
    for (unsigned i=0;i<31;i++) {
        for (unsigned op=0;op<256;op++) {
            FcActorMessage request=fc_actor_message(op,0x51000000u+i,0x80003000u-i,UINT32_MAX-op);
            uint32_t result=fc_check_delivery(targets[i],request);
            ++count;
            assert(result==(0x80000000u|(i+1)) && visits==count);
            assert(seen.method==request.method && seen.actor==request.actor);
            assert(seen.argument==request.argument && seen.extra==request.extra);
        }
    }
    FcDamagePacket packet={.amount=UINT16_MAX,.flags=1};
    FcActorImpact impact={.kind=16,.amount=7};
    FcActorRequest request={.target=FC_ACTOR_REMAINS};
    FcActorSetup definition={.target=FC_ACTOR_AIMING};
    FcFieldRelease pass={.x=FC_RELEASE_STEP};
    FcActorMessage loaded={.method=FC_ACTOR_INIT_METHOD,.actor=43,.setup=&definition};
    FcActorMessage tick={.method=FC_ACTOR_TICK_METHOD,.actor=45,.field_release=&pass};
    for (unsigned i=0;i<31;i++) {
        assert(fc_check_delivery(targets[i],fc_packet_message(41,&packet))==(0x80000000u|(i+1)));
        assert(seen.packet==&packet && seen.actor==41 && seen.method==FC_HIT_PACKET);
        assert(fc_check_delivery(targets[i],fc_impact_message(42,&impact,13))==(0x80000000u|(i+1)));
        assert(seen.impact==&impact && seen.actor==42 && seen.method==FC_HIT_IMPACT && seen.extra==13);
        assert(fc_check_delivery(targets[i],loaded)==(0x80000000u|(i+1)));
        assert(seen.setup==&definition && !seen.request && seen.actor==43);
        assert(fc_check_delivery(targets[i],fc_init_message(44,&request))==(0x80000000u|(i+1)));
        assert(seen.request==&request && !seen.setup && seen.actor==44);
        assert(fc_check_delivery(targets[i],tick)==(0x80000000u|(i+1)));
        assert(seen.field_release==&pass && seen.actor==45);
        count+=5;
        assert(visits==count);
    }
    const unsigned invalid[]={FC_ACTOR_NONE,32,255,0x10001,UINT32_MAX};
    for (unsigned i=0;i<sizeof invalid/sizeof *invalid;i++) {
        assert(fc_check_delivery((enum FcActorHandler)invalid[i],seen)==0);
        assert(visits==count);
    }
    FcActorMessage outer=fc_actor_message(0x1f00,0x10100,17,8);
    assert(fc_check_delivery(FC_ACTOR_PLAYER,outer)==(0x80000000u|1));
    assert(visits==count+2 && seen.actor==outer.actor && seen.argument==17);
    return 0;
}
