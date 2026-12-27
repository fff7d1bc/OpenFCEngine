/* Actor catalog slots and per-class responses to contact and damage. */
#include <assert.h>
#include <stdio.h>
#include "gameplay/combat/native_combat.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/actors/actor_dispatch_rules.h"

static void catalog(void) {
    assert(FC_CATALOG_CLASSES==80 && FC_CLASS_PLAYER==1);
    assert(FC_CLASS_PLAYER_PROXY==18 && FC_CLASS_COMPOUND_PART==21);
    assert(fc_catalog_handler(0)==FC_ACTOR_PLAYER);
    for (unsigned i=0;i<27;i++) {
        enum FcActorHandler handler=fc_catalog_handler(i);
        assert(handler!=FC_ACTOR_NONE && handler!=FC_ACTOR_PLAYER_PROXY &&
               handler!=FC_ACTOR_COMPOUND_PART);
        assert((handler==FC_ACTOR_AIMING)==(i==2 || i==3 || i==17 || i==20 || i==23));
        assert((handler==FC_ACTOR_TRIGGER)==(i==9 || i==25));
    }
    for (unsigned i=27;i<256;i++) assert(fc_catalog_handler(i)==FC_ACTOR_NONE);
    assert(fc_catalog_handler(256)==FC_ACTOR_NONE);
    assert(fc_catalog_handler(UINT32_MAX)==FC_ACTOR_NONE);
}

static void split_and_mine_methods(void) {
    /* A packet may be forwarded. The pair query checks exclusions.
       Contact marks the projectile for death on a later pass. */
    assert(fc_split_mine_action(9)==FC_PROJECTILE_PACKET);
    assert(fc_split_mine_action(10)==FC_PROJECTILE_QUERY);
    assert(fc_split_mine_action(11)==FC_PROJECTILE_CONTACT);
    assert(fc_split_mine_action(4)==FC_PROJECTILE_DEATH);
    assert(fc_split_mine_action(5)==FC_PROJECTILE_IGNORE);
    assert(fc_split_mine_action(1)==FC_PROJECTILE_SIZE);
    assert(fc_split_mine_action(2)==FC_PROJECTILE_INIT);
    assert(fc_split_mine_action(6)==FC_PROJECTILE_TICK);
    const uint32_t common[]={0,3,7,8,12,14,0x1000a,UINT32_MAX};
    for (unsigned i=0;i<sizeof common/sizeof *common;i++)
        assert(fc_split_mine_action(common[i])==FC_PROJECTILE_COMMON);
}

static void linked_model(void) {
    /* A class 33 owner builds a model and an extra aiming component.
       The extra uses class 6 so it won't build another model. */
    assert(fc_catalog_handler(fc_catalog_slot(11))==FC_ACTOR_LINKED_MODEL);
    for (unsigned type=0;type<=UINT8_MAX;type++) {
        assert(fc_component_builds_link(type)==(type==8 || type==33 || type==36));
        if (type==6 || fc_component_builds_link(type))
            assert(fc_catalog_handler(fc_catalog_slot(type))==FC_ACTOR_AIMING);
    }

    assert(fc_linked_model_action(1)==FC_LINK_SIZE);
    assert(fc_linked_model_action(2)==FC_LINK_INIT);
    assert(fc_linked_model_action(6)==FC_LINK_TICK);
    assert(fc_linked_model_action(10)==FC_LINK_PAIR_QUERY);
    const uint32_t common[]={0,3,4,5,7,8,12,13,15,0x1000a,UINT32_MAX};
    for (unsigned i=0;i<sizeof common/sizeof *common;i++)
        assert(fc_linked_model_action(common[i])==FC_LINK_COMMON);

    static const struct {
        unsigned method;
        const char *name;
        enum FcLinkedModelAction action;
        enum FcLinkedHit attached;
    } hits[]={
        { 9,"hit packet",FC_LINK_PACKET, FC_LINK_IGNORE_PACKET},
        {11,"contact",   FC_LINK_CONTACT,FC_LINK_CALL_PARENT},
        {14,"impact",    FC_LINK_IMPACT, FC_LINK_CALL_PARENT}
    };
    static const char *const result[]={
        [FC_LINK_COMMON_HIT]="common handler",
        [FC_LINK_IGNORE_PACKET]="ignored",
        [FC_LINK_CALL_PARENT]="parent"
    };
    for (unsigned i=0;i<sizeof hits/sizeof *hits;i++) {
        enum FcLinkedModelAction action=fc_linked_model_action(hits[i].method);
        assert(action==hits[i].action);
        enum FcLinkedHit alone=fc_linked_model_hit(action,false);
        enum FcLinkedHit attached=fc_linked_model_hit(action,true);
        assert(alone==FC_LINK_COMMON_HIT && attached==hits[i].attached);
        printf("Method %u (%s) -> standalone %s, attached %s\n",
               hits[i].method,hits[i].name,result[alone],result[attached]);
    }
}

static void pickup_contact(void) {
    for (unsigned raw=0;raw<=UINT16_MAX;raw++)
        assert(fc_pickup_notifies_captain((int16_t)raw)==(raw<0x8000));
}

static void pad_contact(void) {
    for (unsigned mode=0;mode<=UINT8_MAX;mode++) {
        enum FcContactQuery request=fc_pad_query(mode);
        if (mode==0) assert(request==FC_QUERY_ACTOR);
        else if (mode==2) assert(request==FC_QUERY_ACTOR_AND_PLAYERS);
        else assert(request==FC_NO_USE_QUERY);
    }
    /* A skipped or rejected query still admits the pair. Only a
       nonzero low byte can start the pad's own contact test. */
    for (unsigned low=0;low<=UINT8_MAX;low++) {
        FcPadResult plain=fc_pad_result(low);
        FcPadResult mixed=fc_pad_result(0x53147500u|low);
        assert(plain.pair_result==1 && mixed.pair_result==1);
        assert(plain.try_grant==(low!=0) && mixed.try_grant==(low!=0));
    }
}

static void trigger_contact(void) {
    for (unsigned flags=0;flags<=UINT8_MAX;flags++) {
        enum FcContactQuery request=fc_trigger_query(flags);
        if (flags&16) assert(request==FC_NO_USE_QUERY);
        else if (flags&4) assert(request==FC_QUERY_ACTOR_AND_PLAYERS);
        else assert(request==FC_QUERY_ACTOR);
    }
    /* The attached trigger can return a nonzero word with a zero
       low byte, and can change the flags after the first check. */
    const uint32_t replies[]={0,1,0x202,0x51000000,UINT32_MAX};
    for (unsigned i=0;i<sizeof replies/sizeof *replies;i++) {
        for (unsigned current=0;current<=UINT8_MAX;current++) {
            uint32_t expected=(current&4) ? 0 : replies[i];
            assert(fc_trigger_same_tick(replies[i],current)==expected);
        }
    }
}

static void linked_methods(void) {
    static const enum FcPilotAction player[]={
        FC_PILOT_SIZE,FC_PILOT_INIT,FC_PILOT_EMPTY,FC_PILOT_DEATH,FC_PILOT_RELEASE,FC_PILOT_TICK,
        FC_PILOT_COMMON,FC_PILOT_COMMON,FC_PILOT_HIT,FC_PILOT_DIFFERENT,FC_PILOT_CONTACT,
        FC_PILOT_COMMON,FC_PILOT_COMMON,FC_PILOT_CONTACT
    };
    static const enum FcBodyAction proxy[]={
        FC_BODY_SIZE,FC_BODY_INIT,FC_BODY_DRAW,FC_BODY_STOP,FC_BODY_COMMON,FC_BODY_EMPTY,
        FC_BODY_COMMON,FC_BODY_COMMON,FC_BODY_EMPTY,FC_BODY_DIFFERENT,FC_BODY_CONTACT,
        FC_BODY_COMMON,FC_BODY_COMMON,FC_BODY_CONTACT
    };
    static const enum FcPartAction part[]={
        FC_PART_SIZE,FC_PART_INIT,FC_PART_EMPTY,FC_PART_COMMON,FC_PART_RELEASE,
        FC_PART_EMPTY,FC_PART_COMMON,FC_PART_COMMON,FC_PART_DAMAGE,FC_PART_DIFFERENT,
        FC_PART_CONTACT,FC_PART_COMMON,FC_PART_COMMON,FC_PART_CONTACT
    };
    for (uint32_t method=0;method<=UINT16_MAX;method++) {
        FcLinkedMethods m=fc_linked_methods(method);
        uint32_t i=method-1;
        assert(m.player==(i<14?player[i]:FC_PILOT_COMMON));
        assert(m.proxy==(i<14?proxy[i]:FC_BODY_COMMON));
        assert(m.part==(i<14?part[i]:FC_PART_COMMON));
    }
    FcLinkedMethods unknown=fc_linked_methods(UINT32_MAX);
    assert(unknown.player==FC_PILOT_COMMON && unknown.proxy==FC_BODY_COMMON &&
           unknown.part==FC_PART_COMMON);
}

static void compound_parts(void) {
    for (unsigned i=0;i<256;i++) {
        enum FcActorHandler owner=fc_part_owner(i);
        assert(owner==(i==20?FC_ACTOR_CARRIER:i==28?FC_ACTOR_SQUAD:FC_ACTOR_NONE));
        int independent=i&1;
        assert(fc_part_attached(i)==!independent);
        assert(fc_part_response(FC_PART_DAMAGE,i)==(independent?FC_PART_LOCAL:FC_PART_IGNORE));
        assert(fc_part_response(FC_PART_CONTACT,i)==(independent?FC_PART_LOCAL:FC_PART_FORWARD));
        enum FcPartResponse release=independent?FC_PART_LOCAL:FC_PART_MARK_OWNER_DYING;
        assert(fc_part_response(fc_linked_methods(5).part,i)==release);
        assert(fc_part_response(FC_PART_AFTER_UNLINK,i)==release);
        assert(fc_part_response(fc_linked_methods(4).part,i)==FC_PART_LOCAL);
        /* There are normally four slots. The search uses the signed
           count as stored, without clamping a longer positive span. */
        for (unsigned slot=0;slot<=127;slot++)
            assert(fc_squad_in_span(slot,(int8_t)i)==(i<128 && slot<i));
    }
}

static void packet_after_script(void) {
    const int32_t amounts[]={INT32_MIN,-1,0,1,7,32767,32768,65535,65536,65537,INT32_MAX};
    for (unsigned i=0;i<sizeof amounts/sizeof *amounts;i++) {
        int32_t result=amounts[i];
        FcPlayerPacket packet=fc_pilot_damage_packet(result);
        assert(packet.amount==(uint32_t)(result>0?result:0));
        assert(packet.proxy_mark==(result>0?1u<<25:0));
        for (uint32_t health=0;health<=UINT16_MAX;health++) {
            uint32_t expected=(health+packet.amount)%65536;
            assert(fc_pilot_undo_common_damage(health,packet)==expected);
        }
    }
    /* A script may leave a different health than the initial deduction.
       Charge the player using the full amount even if its low half wraps. */
    FcPlayerPacket packet=fc_pilot_damage_packet(65545);
    assert(fc_pilot_undo_common_damage(65531,packet)==4 && packet.amount==65545);
}

static void aircraft_stop(void) {
    for (unsigned movement=0;movement<=UINT8_MAX;movement++) {
        enum FcFlightStop action=fc_flight_stop(movement);
        assert(action==(movement==5 ? FC_STOP_FORWARD :
                       movement==3 ? FC_STOP_KEEP_FALLING : FC_STOP_CHOOSE));
    }
    for (unsigned type=0;type<=UINT8_MAX;type++) {
        for (unsigned roll=0;roll<16;roll++) {
            bool scatter=type==37 || roll<=9;
            assert(fc_flight_stop_scatters(type,roll)==scatter);
            assert(fc_flight_stop_scatters(type,0xfffffff0u+roll)==scatter);
        }
    }
    for (unsigned bits=0;bits<4096;bits++) {
        uint32_t expected=(uint32_t)((int)bits-2048);
        assert(fc_flight_bank_kick(bits)==expected);
        assert(fc_flight_bank_kick(0xfffff000u+bits)==expected);
    }
}

static void captain_after_landing(void) {
    for (unsigned ticks=0;ticks<=UINT16_MAX;ticks++) {
        assert(fc_captain_reset_due(ticks)==(ticks==0 || ticks>=32768));
    }
    for (unsigned level=0;level<10;level++) {
        uint16_t delay=fc_flight_landing_delay(level);
        assert(delay==2100-150*level);
        assert(!fc_captain_reset_due(fc_flight_countdown(delay,delay-1)));
        assert(fc_captain_reset_due(fc_flight_countdown(delay,delay)));
        assert(!fc_flight_due(fc_flight_countdown(delay,delay)));
        assert(fc_captain_reset_due(fc_flight_countdown(delay,delay+1)));
    }
    /* A negative stored value can wrap back to a positive one. */
    assert(!fc_captain_reset_due(fc_flight_countdown(0x8000,12)));
    assert(fc_captain_reset_due(fc_flight_countdown(0x7fff,0xffff)));
}

int main(void) {
    catalog();
    split_and_mine_methods();
    linked_model();
    pickup_contact();
    pad_contact();
    trigger_contact();
    linked_methods();
    compound_parts();
    packet_after_script();
    aircraft_stop();
    captain_after_landing();
    return 0;
}
