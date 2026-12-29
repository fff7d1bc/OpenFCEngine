/* A synthetic mission sends real instructions through the expression
 * interpreter, actor list and inbox. The numeric bytes are independent
 * of the opcode names so a wrong name or destination cannot mask a swap. */
#include "resources/game_stream.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "math/native_rng.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "platform/records.h"
#include "platform/game_memory.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/scripts/native_messages.h"
#include "script_program.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "gameplay/scripts/rewrite_message_layout.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
/* Keep the mission globals and the linked actor list in one arena. */
static _Alignas(uint32_t) uint8_t memory[0x520000];
enum { OWNER=0x1000, GROUP=0x4000, TEAM=0x3000, NUMBER=0x2000,
       PROGRAM=0x20000, ARGUMENT=0x1215 };
static uint32_t expected_command,other_command;

/* The program only uses direct calls. Fail on any unplanned callback. */
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message;
    abort();
}
uint32_t fc_random_primary(void) { abort(); }
uint32_t fc_stream_append(uint32_t key) { (void)key; abort(); }
uint32_t fc_stream_first(uint32_t key) { (void)key; abort(); }
int fc_stream_request(uint32_t key,uint32_t actor,int force) {
    (void)key; (void)actor; (void)force; abort();
}
uint32_t fc_read_actor_attribute(uint32_t number,uint32_t field) { (void)number; (void)field; abort(); }
void fc_region_message(uint32_t key,uint32_t command,uint32_t value) {
    (void)key; (void)command; (void)value; abort();
}
void fc_set_rule_uses(uint32_t row,uint32_t command,uint32_t uses) {
    (void)row; (void)command; (void)uses; abort();
}

/* Check the remaining three-operand destinations at the call boundary. */
static void destination(unsigned op,uint32_t key,uint32_t command,uint32_t value) {
    assert(!other_command && key==8 && command==expected_command && value==ARGUMENT);
    other_command=op;
}
void fc_set_graph_node_flag(uint32_t graph,uint32_t close_node,uint32_t index) {
    destination(0x3b,graph,close_node,index);
}
void fc_visit_spawns(FcSpawnSelection which,uint32_t selector,uint32_t method,uint32_t value) {
    assert(which==FC_LOOKUP_ID || which==FC_LOOKUP_GROUP);
    destination(which==FC_LOOKUP_ID?0x3c:0x3d,selector,method,value);
}
void fc_edit_prop(uint32_t number,uint32_t command,uint32_t value) {
    destination(0x3e,number,command,value);
}

static void actor(uint32_t p,uint32_t next,uint32_t id,uint16_t number,
                  uint8_t cls,uint8_t group,uint8_t team) {
    memset(memory+pc_inbox_slot(p,0),0,PC_MESSAGE_BYTES*FC_INBOX_SIZE);
    fc_set_u32(p+PC_ACTOR_NEXT,next);
    fc_set_u32(p+PC_ACTOR_ID,id);
    fc_set_u16(p+PC_ACTOR_NUMBER,number);
    fc_set_u8(p+PC_ACTOR_CLASS,cls);
    fc_set_u8(p+PC_ACTOR_GROUP,group);
    fc_set_u8(p+PC_ACTOR_TEAM,team);
}
static void roster(void) {
    /* Only the owner has class 8. The three selectors should find the
     * other three actors. List order intentionally differs from address order. */
    fc_set_u32(PC_ACTOR_HEAD,OWNER);
    actor(OWNER,GROUP,11,1,8,2,1);
    actor(GROUP,TEAM,12,2,1,8,2);
    actor(TEAM,NUMBER,13,3,5,3,8);
    actor(NUMBER,0,14,8,9,4,0);
}

static void send(uint8_t op,uint16_t selector,uint16_t command,uint32_t first,uint32_t second) {
    /* Three big-endian short literals followed by one command and a stop. */
    uint8_t code[]={3,selector>>8,selector, 3,command>>8,command,
                    3,ARGUMENT>>8,ARGUMENT&255, op,0};
    memcpy(memory+PROGRAM,code,sizeof code);
    /* Preserve neighboring slots and each unaddressed actor. A full inbox
       defers delivery. The caller tests that separately by advancing time. */
    const uint32_t actors[]={OWNER,GROUP,TEAM,NUMBER};
    uint8_t expected[4][8];
    for (unsigned i=0;i<4;i++) {
        memcpy(expected[i],memory+pc_inbox_slot(actors[i],0),8);
        if (actors[i]!=first && actors[i]!=second) continue;
        for (unsigned j=0;j<8;j+=2) {
            if (expected[i][j]) continue;
            expected[i][j]=(uint8_t)command;
            expected[i][j+1]=(uint8_t)ARGUMENT;
            break;
        }
    }
    other_command=0;
    expected_command=command;
    assert(fc_run_expression(PROGRAM,0,UINT32_MAX,OWNER)==1);
    for (unsigned i=0;i<4;i++)
        assert(!memcmp(expected[i],memory+pc_inbox_slot(actors[i],0),8));
    assert(other_command==(op>=0x3b?op:0));
}

static void example(uint8_t op,const char *field,uint32_t expected) {
    send(op,8,71,expected,0);
    uint32_t actor=expected;
    printf("0x%02x %s 8 -> actor number %u, class %u\n",
           (unsigned)op,field,(unsigned)fc_get_u16(actor+PC_ACTOR_NUMBER),
           (unsigned)fc_get_u8(actor+PC_ACTOR_CLASS));
}

static void selectors(void) {
    send(0x38,8,105,0,0); /* Ignored special command. */
    example(0x38,"number",NUMBER);
    example(0x39,"group",GROUP);
    example(0x3a,"team",TEAM);
    assert(!fc_get_u8(pc_inbox_slot(OWNER,0)));
    send(0x38,0,71,OWNER,0);
    send(0x39,7,71,0,0);
    fc_set_u16(NUMBER+PC_ACTOR_NUMBER,0x108);
    send(0x38,8,71,0,0);
    send(0x38,0x108,71,NUMBER,0);
    for (unsigned op=0x3b;op<=0x3e;op++) send(op,8,71,0,0);
}

static void broadcast(void) {
    fc_set_u8(NUMBER+PC_ACTOR_GROUP,8);
    send(0x39,8,71,GROUP,NUMBER);
    fc_set_u32(GROUP+PC_ACTOR_ID,0);
    send(0x39,8,71,NUMBER,0);
    /* Roster membership only requires a nonzero identity. */
    fc_set_u32(GROUP+PC_ACTOR_ID,UINT32_MAX);
    send(0x39,8,71,GROUP,NUMBER);
    fc_set_u32(PC_ACTOR_HEAD,0);
    send(0x39,8,71,0,0);
}

static void admission(void) {
    /* A proxy checks the full command before truncation to bytes. */
    fc_set_u8(GROUP+PC_ACTOR_CLASS,FC_CLASS_PLAYER_PROXY);
    send(0x39,8,0x100+FC_CMD_DAMAGE,0,0);
    uint32_t slot=pc_inbox_slot(GROUP,0);
    assert(!fc_get_u8(slot+PC_MESSAGE_COMMAND));
    send(0x39,8,FC_CMD_DAMAGE,GROUP,0);
    assert(fc_get_u8(slot+PC_MESSAGE_COMMAND)==FC_CMD_DAMAGE);
    assert(fc_get_u8(slot+PC_MESSAGE_ARGUMENT)==(ARGUMENT&255));

    /* A full inbox retains both actor address and identity for the retry. */
    for (unsigned i=1;i<FC_INBOX_SIZE;i++) fc_set_u8(pc_inbox_slot(GROUP,i),71);
    send(0x39,8,FC_CMD_DAMAGE,GROUP,0);
    fc_set_u16(slot,0xee00);
    fc_service_actor_messages(599);
    assert(fc_get_u16(slot)==0xee00);
    fc_service_actor_messages(1);
    assert(fc_get_u16(slot)==0x153c);
    fc_set_u8(slot,0);
    fc_service_actor_messages(600);
    assert(fc_get_u16(slot)==0x1500);

    /* A replacement at the same address with the same low ID halfword
       must not receive the old request. */
    fc_set_u8(slot,71);
    send(0x39,8,FC_CMD_DAMAGE,GROUP,0);
    fc_set_u32(GROUP+PC_ACTOR_ID,0x1000c);
    fc_set_u8(slot,0);
    fc_service_actor_messages(600);
    assert(fc_get_u16(slot)==0x1500);
}

static void order(void) {
    /* Only one deferred slot remains. GROUP precedes NUMBER in the list,
       although NUMBER has the lower address. */
    fc_set_u8(NUMBER+PC_ACTOR_GROUP,8);
    for (unsigned i=0;i<4;i++) {
        fc_set_u16(pc_inbox_slot(OWNER,i),71);
        fc_set_u16(pc_inbox_slot(GROUP,i),71);
        fc_set_u16(pc_inbox_slot(NUMBER,i),71);
    }
    for (unsigned i=0;i<15;i++) assert(fc_queue_actor_message(OWNER,71,i,1));
    send(0x39,8,71,GROUP,NUMBER);
    assert(!fc_queue_actor_message(OWNER,71,99,1));
    fc_set_u32(OWNER+PC_ACTOR_ID,0);
    fc_set_u8(pc_inbox_slot(GROUP,0),0);
    fc_set_u8(pc_inbox_slot(NUMBER,0),0);
    fc_service_actor_messages(600);
    assert(fc_get_u16(pc_inbox_slot(GROUP,0))==0x1547);
    assert(!fc_get_u16(pc_inbox_slot(NUMBER,0)));
}

int main(void) {
    for (unsigned i=0;i<sizeof memory/65536;i++)
        fc_record_pages[i]=(FcRecordPage){memory+i*65536,sizeof memory-i*65536};
    roster();
    selectors();
    roster();
    broadcast();
    roster();
    admission();
    roster();
    order();
}

void fc_session_publish_input(void) {}
void fc_session_signal(uint32_t number,uint32_t command,uint32_t value) {
    (void)number;
    assert(command==expected_command && value==ARGUMENT);
}
