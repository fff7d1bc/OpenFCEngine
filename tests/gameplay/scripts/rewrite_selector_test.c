/* A synthetic mission sends real instructions through the expression
 * interpreter, actor list and inbox. The numeric bytes are independent
 * of the opcode names so a wrong name or destination cannot mask a swap. */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/scripts/native_messages.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "gameplay/scripts/rewrite_message_layout.h"

uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_cur_func;
ptrdiff_t g_mem_base;
/* Reserve the guest address range through its last mission globals. */
static _Alignas(uint32_t) uint8_t memory[0x520000];
enum { OWNER=0x1000, GROUP=0x4000, TEAM=0x3000, NUMBER=0x2000,
       STACK=0x10000, PROGRAM=0x20000, ARGUMENT=0x1215 };
static uint32_t recipients[2],attempts,expected_command,other_command;

/* The program only uses direct calls. Fail on any unplanned callback. */
recomp_func_t recomp_lookup(uint32_t va) { (void)va; abort(); }
recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; abort(); }
recomp_func_t recomp_lookup_import(uint32_t va) { (void)va; abort(); }
void FC_ENTRY(fc_guest_rng_draw_primary)(void) { abort(); }
void FC_ENTRY(fc_guest_streamappend)(void) { abort(); }
void FC_ENTRY(fc_guest_streamfirst)(void) { abort(); }
void FC_ENTRY(fc_guest_streamrequest)(void) { abort(); }
void FC_ENTRY(fc_guest_findactor)(void) { abort(); }
void FC_ENTRY(fc_guest_installend)(void) { abort(); }
void FC_ENTRY(fc_guest_retirescript)(void) { abort(); }
void FC_ENTRY(fc_guest_set_rule_uses)(void) { abort(); }

void FC_ENTRY(fc_guest_message_number)(void) { fc_guest_message_number(); }
void FC_ENTRY(fc_guest_message_group)(void) { fc_guest_message_group(); }
void FC_ENTRY(fc_guest_message_team)(void) { fc_guest_message_team(); }
void FC_ENTRY(fc_guest_message_filter)(void) { fc_guest_message_filter(); }
void FC_ENTRY(fc_guest_message_defer)(void) { fc_guest_message_defer(); }
void FC_ENTRY(fc_guest_message_admit)(void) {
    assert(attempts<2 && MEM32(g_esp+16)==1);
    assert(MEM32(g_esp+8)==expected_command && MEM32(g_esp+12)==ARGUMENT);
    recipients[attempts++]=MEM32(g_esp+4);
    fc_guest_message_admit();
}

/* Check the remaining three-operand destinations at the call boundary. */
static void destination(unsigned op) {
    assert(!other_command && MEM32(g_esp+4)==8 && MEM32(g_esp+8)==expected_command);
    assert(MEM32(g_esp+12)==ARGUMENT);
    other_command=op;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_set_graph_node_flag)(void) { destination(0x3b); }
void FC_ENTRY(fc_guest_spawn_id)(void) { destination(0x3c); }
void FC_ENTRY(fc_guest_spawn_group)(void) { destination(0x3d); }
void FC_ENTRY(fc_guest_editprop)(void) { destination(0x3e); }

static void actor(uint32_t p,uint32_t next,uint32_t id,uint16_t number,
                  uint8_t cls,uint8_t group,uint8_t team) {
    memset(memory+pc_inbox_slot(p,0),0,PC_MESSAGE_BYTES*FC_INBOX_SIZE);
    MEM32(p+PC_ACTOR_NEXT)=next;
    MEM32(p+PC_ACTOR_ID)=id;
    MEM16(p+PC_ACTOR_NUMBER)=number;
    MEM8(p+PC_ACTOR_CLASS)=cls;
    MEM8(p+PC_ACTOR_GROUP)=group;
    MEM8(p+PC_ACTOR_TEAM)=team;
}
static void roster(void) {
    /* Only the owner has class 8. The three selectors should find the
     * other three actors. List order intentionally differs from address order. */
    MEM32(PC_ACTOR_HEAD)=OWNER;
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
    attempts=other_command=recipients[0]=recipients[1]=0;
    expected_command=command;
    g_esp=STACK;
    MEM32(STACK)=RECOMP_RETADDR;
    MEM32(STACK+4)=PROGRAM;
    MEM32(STACK+8)=0;
    MEM32(STACK+12)=UINT32_MAX;
    MEM32(STACK+16)=OWNER;
    fc_guest_mission_expression();
    assert(g_esp==STACK+4 && g_eax==1);
    assert(attempts==(unsigned)((first!=0)+(second!=0)));
    assert(recipients[0]==first && recipients[1]==second);
    assert(other_command==(op>=0x3b?op:0));
}

static void example(uint8_t op,const char *field,uint32_t expected) {
    send(op,8,71,expected,0);
    uint32_t actor=recipients[0];
    printf("0x%02x %s 8 -> actor number %u, class %u\n",
           (unsigned)op,field,(unsigned)MEM16(actor+PC_ACTOR_NUMBER),
           (unsigned)MEM8(actor+PC_ACTOR_CLASS));
}

static void selectors(void) {
    example(0x38,"number",NUMBER);
    example(0x39,"group",GROUP);
    example(0x3a,"team",TEAM);
    assert(!MEM8(pc_inbox_slot(OWNER,0)));
    send(0x38,0,71,OWNER,0);
    send(0x39,7,71,0,0);
    MEM16(NUMBER+PC_ACTOR_NUMBER)=0x108;
    send(0x38,8,71,0,0);
    send(0x38,0x108,71,NUMBER,0);
    for (unsigned op=0x3b;op<=0x3e;op++) send(op,8,71,0,0);
}

static void broadcast(void) {
    MEM8(NUMBER+PC_ACTOR_GROUP)=8;
    send(0x39,8,71,GROUP,NUMBER);
    MEM32(GROUP+PC_ACTOR_ID)=0;
    send(0x39,8,71,NUMBER,0);
    /* Roster membership only requires a nonzero identity. */
    MEM32(GROUP+PC_ACTOR_ID)=UINT32_MAX;
    send(0x39,8,71,GROUP,NUMBER);
    MEM32(PC_ACTOR_HEAD)=0;
    send(0x39,8,71,0,0);
}

static void admission(void) {
    /* Matching the group gives an attempt. A proxy checks the full command
     * before the inbox truncates the accepted command and payload to bytes. */
    MEM8(GROUP+PC_ACTOR_CLASS)=FC_CLASS_PLAYER_PROXY;
    send(0x39,8,0x100+FC_CMD_DAMAGE,GROUP,0);
    uint32_t slot=pc_inbox_slot(GROUP,0);
    assert(!MEM8(slot+PC_MESSAGE_COMMAND));
    send(0x39,8,FC_CMD_DAMAGE,GROUP,0);
    assert(MEM8(slot+PC_MESSAGE_COMMAND)==FC_CMD_DAMAGE);
    assert(MEM8(slot+PC_MESSAGE_ARGUMENT)==(ARGUMENT&255));

    /* A full inbox retains both actor address and identity for the retry. */
    for (unsigned i=1;i<FC_INBOX_SIZE;i++) MEM8(pc_inbox_slot(GROUP,i))=71;
    send(0x39,8,FC_CMD_DAMAGE,GROUP,0);
    uint32_t pending=pc_retry_slot(0);
    assert(MEM32(PC_RETRY_MASK)==1 && MEM32(pending+PC_RETRY_ACTOR)==GROUP);
    assert(MEM32(pending+PC_RETRY_ID)==12 && MEM16(pending+PC_RETRY_TIMER)==FC_RETRY_PERIOD);
    assert(MEM8(pending+PC_MESSAGE_COMMAND)==FC_CMD_DAMAGE);
    assert(MEM8(pending+PC_MESSAGE_ARGUMENT)==(ARGUMENT&255));
}

int main(void) {
    g_mem_base=(ptrdiff_t)memory;
    roster();
    selectors();
    roster();
    broadcast();
    roster();
    admission();
}
