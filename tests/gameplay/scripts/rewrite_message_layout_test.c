/* Byte widths and locations in actor, deferred queue and schedule records. */
#include <assert.h>
#include "gameplay/scripts/rewrite_message_layout.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "resources/rewrite_resource_layout.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/rewrite_session_layout.h"

int main(void) {
    uint32_t actor=0x1000;
    assert(PC_ACTOR_SERIAL==0x4a2914 && PC_ACTOR_TAIL==0x50e404);
    assert(pc_actor_link_after(0)==0x50e400 && pc_actor_link_after(actor)==actor);
    for (unsigned i=0;i<4;i++) {
        uint32_t slot=pc_inbox_slot(actor,i);
        assert(slot+PC_MESSAGE_COMMAND==actor+12+2*i);
        assert(slot+PC_MESSAGE_ARGUMENT==actor+13+2*i);
    }
    assert(pc_inbox_slot(actor,4)==actor+PC_ACTOR_NUMBER);
    assert(PC_ACTOR_ID==8 && PC_ACTOR_CLASS==22 && PC_ACTOR_GROUP==23 && PC_ACTOR_TEAM==24);
    assert(PC_ACTOR_CHANNEL==33 && PC_ACTOR_CHANNEL_HANDLE==34 && PC_ACTOR_PARTS==344);
    assert(PC_ACTOR_PROXY==220 && PC_ACTOR_HEALTH==28 && PC_ACTOR_FLAGS==36);
    assert(PC_SQUAD_PART_COUNT==115 && PC_ACTOR_REMAINS==116 && PC_ACTOR_KILLER==140);
    assert(PC_ACTOR_HIT_SCRIPT==148 && PC_ACTOR_RETIRE_SCRIPT==152 && PC_ACTOR_EVENT_SCRIPT==156);
    for (unsigned i=0;i<16;i++) {
        uint32_t slot=pc_retry_slot(i);
        assert(slot==0x4a2918+12*i);
        assert(slot+PC_RETRY_TIMER==slot+2 && PC_RETRY_ACTOR==4 && PC_RETRY_ID==8);
    }
    assert(PC_RETRY_MASK==0x4a2a98);
    assert(PC_MISSION_ACCOUNTED==0x511e4c && PC_MISSION_CLOCK==0x511ee4);
    assert(PC_MISSION_DELTA==0x511f58 && PC_MISSION_COUNTDOWN==0x511fc0);
    assert(PC_SESSION==0x511f80 && PC_SESSION_REFERENCES==0xe4 && PC_PENDING_SOUND==0x511f8c);
    assert(PC_SCRIPT_USERS==0x511e48 && PC_SCRIPT_SAMPLES==0x511f84 && PC_SCRIPT_TIMERS==0x511f88);
    assert(pc_rule_field(0x2000,1,FC_USES)==0x2014);
    assert(pc_rule_field(0x2000,1,FC_PERIOD)==0x2018);
    assert(pc_rule_field(0x2000,1,FC_COUNTDOWN)==0x201c);
    assert(pc_rule_field(0x2000,1,FC_CONDITION)==0x2020);
    assert(pc_rule_field(0x2000,1,FC_ACTION_PROGRAM)==0x2024);
    assert(pc_rule_field(0xfffffff0,1,FC_USES)==4);
    assert(PC_RULE_TABLE==0x4a28d8 && PC_RULE_COUNT==0x4a28dc);
    assert(pc_rule_from_period(0x2018,FC_COUNTDOWN)==0x201c);
    assert(pc_rule_from_period(0x2018,FC_CONDITION)==0x2020);
    assert(pc_rule_from_period(0x2018,FC_ACTION_PROGRAM)==0x2024);
    assert(PC_RPNS_BASE==0x511f74 && PC_RESOURCE_TAG==24);
    assert(PC_RESOURCE_NEXT==12 && PC_RESOURCE_PREVIOUS==16);
    assert(pc_resource_offset_slot(0x1200,0)==0x1224);
    assert(pc_resource_offset_slot(0x1200,1)==0x1228);
    assert(pc_resource_offset_slot(0x1200,2)==0x122c);
    assert(PC_CHUNK_SPAN==4 && PC_CHUNK_HEADER_BYTES==12);
    assert(PC_ORDER_CONDITION==24 && PC_ORDER_ACTION==28);
    assert(PC_ORDER_REMAINING==18 && PC_ORDER_LIVE==22);
    assert(PC_ORDER_REQUEST==32 && PC_ORDER_TEMPLATE==40);
    assert(pc_order_player(0)==0x511fd0 && pc_order_player(1)==0x511fd4);
    for (unsigned i=0;i<4;i++) {
        assert(pc_order_counter(0x1000,i,PC_ORDER_RELEASED)==0x1000+4*i);
        assert(pc_order_counter(0x1000,i,PC_ORDER_CREATED)==0x1002+4*i);
        assert(pc_order_counter(0x1000+PC_ORDER_CPU_COUNTERS,i,PC_ORDER_RELEASED)==0x1028+4*i);
        assert(pc_order_counter(0x1000+PC_ORDER_CPU_COUNTERS,i,PC_ORDER_CREATED)==0x102a+4*i);
    }
    return 0;
}
