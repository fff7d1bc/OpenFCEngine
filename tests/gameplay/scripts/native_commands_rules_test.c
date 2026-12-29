/* A squad with two holes must visit its fourth slot even when its live
   count says one. Use the same command pass that handles script inboxes. */
#include "active_slots.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "platform/records.h"
#include "gameplay/actors/actor_callbacks.h"
#include "wreckage_queries.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "gameplay/scripts/rewrite_message_layout.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static _Alignas(uint32_t) uint8_t memory[0x520000];
enum { SQUAD=0x1000, FIRST=0x2000, FOURTH=0x3000 };

/* These commands make no calls outside the actor and its parts. */
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message; abort();
}
void fc_stop_actor_sound(int channel) { (void)channel; abort(); }
static void observe_script(uint32_t mode) { (void)mode; abort(); }
void fc_set_actor_effect(uint32_t actor,uint8_t value,int start) {
    (void)actor; (void)value; (void)start; abort();
}

static unsigned health(uint32_t actor) { return fc_get_u16(actor+PC_ACTOR_HEALTH); }

static void check(unsigned code,unsigned self,unsigned part) {
    uint32_t slot=pc_inbox_slot(SQUAD,0);
    fc_set_u16(slot,code+3*256);
    fc_process_actor_commands();
    assert(!fc_get_u8(slot));
    assert(health(SQUAD)==self && health(FIRST)==part && health(FOURTH)==part);
    printf("Command %u with 3 -> squad %u, first part %u, fourth part %u\n",
           code,health(SQUAD),health(FIRST),health(FOURTH));
}

int main(void) {
    fc_trace_wreckage(observe_script,NULL);
    for (unsigned i=0;i<sizeof memory/65536;i++)
        fc_record_pages[i]=(FcRecordPage){memory+i*65536,sizeof memory-i*65536};
    fc_test_set_active_count(1);
    fc_test_set_active_slot(0,SQUAD);
    fc_set_u32(SQUAD+PC_ACTOR_ID,1);
    fc_set_u8(SQUAD+PC_ACTOR_CLASS,28);
    fc_set_u8(SQUAD+PC_SQUAD_PART_COUNT,1);
    fc_set_u32(SQUAD+PC_ACTOR_PARTS,FIRST);
    fc_set_u32(SQUAD+PC_ACTOR_PARTS+12,FOURTH);
    check(56,300,300);
    check(65,3,300);
}

uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t actor) {
    (void)program; (void)event; (void)initial; (void)actor; abort();
}
