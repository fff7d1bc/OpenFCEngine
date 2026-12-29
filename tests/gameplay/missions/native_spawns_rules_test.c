/* A single invented spawn point. Keep the clock and both request counts in
   real mission records. Count attempts without constructing any actors. */
#include <assert.h>
#include <stdio.h>
#include "gameplay/actors/rewrite_actor_order.h"
#include "platform/records.h"
#include "spawn_queries.h"

enum {
    TABLE=0x10000, ENTRY=0x10100, POINT=0x10200, TEMPLATE=0x10300,
    LIVE=POINT+PC_ORDER_LIVE, REMAINING=POINT+PC_ORDER_REMAINING,
    FLAGS=POINT+PC_ORDER_FLAGS, TIME=POINT+PC_ORDER_TIME
};

static uint8_t arena[65536],world[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena}, [0x4a]={world,sizeof world}
};

static unsigned attempts,selected;

static void attempt(uint32_t entry) {
    assert(entry==ENTRY);
    ++attempts;
}

static void observe(FcSpawnSelection which,uint32_t key,uint32_t entry,uint32_t method,uint32_t value) {
    assert(which==FC_LOOKUP_ID && key==8 && entry==ENTRY);
    assert(method==FC_SPAWN_SET_ENABLED || method==FC_SPAWN_REQUEST);
    assert(value<=1);
    ++selected;
}

static void send(uint32_t method,uint32_t value) {
    selected=0;
    fc_test_select_spawns(FC_LOOKUP_ID,8,method,value,observe);
    assert(selected==1);
}

static void periodic(void) {
    assert(FC_SPAWN_SET_ENABLED==70);
    fc_set_u16(FLAGS,1);
    fc_set_u16(TIME,5);
    fc_set_u16(POINT+PC_ORDER_PERIOD,8);
    fc_test_spawn_attempts(6,attempt);
    assert(fc_get_u16(TIME)==5 && !attempts);
    send(FC_SPAWN_SET_ENABLED,1);
    assert(!fc_get_u16(TIME) && !fc_get_u16(FLAGS));
    fc_test_spawn_attempts(0,attempt);
    assert(!attempts);
    printf("After enable, timer %u -> %u attempts\n",(unsigned)fc_get_u16(TIME),attempts);
    fc_test_spawn_attempts(1,attempt);
    assert(attempts==1 && fc_get_u16(TIME)==7);
    printf("One unit later -> %u periodic attempt, timer %u\n",attempts,(unsigned)fc_get_u16(TIME));
    send(FC_SPAWN_SET_ENABLED,1);
    assert(fc_get_u16(TIME)==7);
    fc_test_spawn_attempts(7,attempt);
    assert(attempts==1 && !fc_get_u16(TIME));
    fc_test_spawn_attempts(1,attempt);
    assert(attempts==2 && fc_get_u16(TIME)==7);
}

static void queued(void) {
    attempts=0;
    assert(FC_SPAWN_REQUEST==71);
    fc_set_u16(LIVE,1);
    send(FC_SPAWN_REQUEST,1);
    assert(!fc_get_u16(FLAGS));
    fc_set_u16(LIVE,0);
    fc_set_u16(REMAINING,0);
    send(FC_SPAWN_REQUEST,1);
    assert(!fc_get_u16(FLAGS));
    fc_set_u16(REMAINING,10);
    send(FC_SPAWN_REQUEST,1);
    send(FC_SPAWN_REQUEST,0);
    assert(fc_get_u16(FLAGS)==0x1100 && !attempts);

    /* A different actor filled the last slot after both requests. */
    fc_set_u16(LIVE,1);
    fc_test_spawn_attempts(1,attempt);
    assert(attempts==2 && !fc_get_u16(FLAGS));
    fc_test_spawn_attempts(1,attempt);
    assert(attempts==2 && !fc_get_u16(FLAGS));
    printf("Point filled after two orders -> %u queued attempts\n",attempts);

    fc_set_u16(LIVE,0);
    send(FC_SPAWN_REQUEST,1);
    send(FC_SPAWN_SET_ENABLED,0);
    assert(fc_get_u16(FLAGS)==0x101);
    fc_test_spawn_attempts(1,attempt);
    assert(attempts==3 && fc_get_u16(FLAGS)==1 && fc_get_u16(TIME)==7);
}

static void packed_counts(void) {
    /* Queue one can set, but cannot toggle, the low bit of queue two.
       Overflow of queue two drops off the end of the record field. */
    for (unsigned second=0;second<=1;++second) {
        fc_set_u16(FLAGS,(second<<12)|0x0f05);
        send(FC_SPAWN_REQUEST,1);
        assert(fc_get_u16(FLAGS)==0x1005);
    }
    fc_set_u16(FLAGS,0xf105);
    send(FC_SPAWN_REQUEST,0);
    assert(fc_get_u16(FLAGS)==0x0105);
}

int main(void) {
    fc_set_u32(PC_ORDER_TABLE,TABLE);
    fc_set_u32(TABLE,1);
    fc_set_u32(TABLE+4,ENTRY);
    fc_set_u32(ENTRY+PC_ORDER_DESCRIPTOR,POINT);
    fc_set_u32(POINT+PC_ORDER_TEMPLATE,TEMPLATE);
    fc_set_u32(TEMPLATE,8);
    fc_set_u16(POINT+PC_ORDER_LIMIT,1);
    fc_set_u16(REMAINING,1);
    periodic();
    queued();
    packed_counts();
    return 0;
}
