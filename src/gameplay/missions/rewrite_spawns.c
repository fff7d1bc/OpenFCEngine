/* Visit mission spawn descriptors in file order. A successful order can
   change later slots, the completion script and the live actor count. */
#include "platform/records.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "rewrite_spawns.h"

typedef struct {
    uint32_t table,entry,descriptor,selector,method,value;
    FcSpawnSelection which;
} SpawnVisit;

static uint32_t address(const SpawnVisit *visit,FcSpawnField field) {
    static const uint8_t offsets[]={
        [FC_SPAWN_LIMIT]=PC_ORDER_LIMIT, [FC_SPAWN_LIVE]=PC_ORDER_LIVE,
        [FC_SPAWN_REMAINING]=PC_ORDER_REMAINING,
        [FC_SPAWN_TIME]=PC_ORDER_TIME, [FC_SPAWN_PERIOD]=PC_ORDER_PERIOD,
        [FC_SPAWN_FLAGS]=PC_ORDER_FLAGS, [FC_SPAWN_LOW_FLAGS]=PC_ORDER_FLAGS,
        [FC_SPAWN_FIRST_QUEUE]=PC_ORDER_FLAGS, [FC_SPAWN_SECOND_QUEUE]=PC_ORDER_FLAGS
    };
    return visit->descriptor+offsets[field];
}
static uint16_t read_field(void *context,FcSpawnField field) {
    uint32_t p=address(context,field);
    return field==FC_SPAWN_LOW_FLAGS?fc_get_u8(p):fc_get_u16(p);
}
static void publish(void *context,FcSpawnField field,uint16_t value) {
    uint32_t p=address(context,field);
    if (field==FC_SPAWN_LOW_FLAGS) fc_set_u8(p,value);
    else fc_set_u16(p,value);
}
static void attempt(void *context,FcSpawnSource source,uint16_t left,uint16_t period,uint16_t time) {
    (void)source;
    (void)left;
    (void)period;
    (void)time;
    const SpawnVisit *visit=context;
    fc_request_actor(visit->entry);
}
static uint32_t select_slot(void *context,uint32_t index) {
    SpawnVisit *visit=context;
    visit->entry=fc_get_u32(visit->table+4+4*index);
    visit->descriptor=fc_get_u32(visit->entry+PC_ORDER_DESCRIPTOR);
    if (visit->which==FC_SERVICE_ALL) return 0;
    uint32_t definition=fc_get_u32(visit->descriptor+PC_ORDER_TEMPLATE);
    if (visit->which==FC_LOOKUP_ID) return fc_get_u32(definition);
    return fc_get_u8(definition+PC_ORDER_KIND);
}
static void admit(void *context) {
    SpawnVisit *visit=context;
#ifdef FC_TEST_MISSION_SCRIPT
    fc_test_spawn(visit->which,visit->selector,visit->entry,visit->method,visit->value);
#endif
    /* Reopen the entry after selection. The table length is fixed
       throughout the visit, while entries and their links stay live. */
    visit->descriptor=fc_get_u32(visit->entry+PC_ORDER_DESCRIPTOR);
    const FcSpawnRecord record={visit,read_field,publish,NULL};
    fc_spawn_apply(&record,visit->method,visit->value);
}
static void finish(void *context,uint32_t remaining) {
    (void)context;
    (void)remaining;
}

void fc_visit_spawns(FcSpawnSelection which,uint32_t selector,uint32_t method,uint32_t value) {
    SpawnVisit visit={.table=fc_get_u32(PC_ORDER_TABLE),.selector=selector,.method=method,.value=value,.which=which};
    uint32_t count=fc_get_u32(visit.table);
    if ((int32_t)count<=0) return;
    const FcSpawnRegistry list={&visit,count,select_slot,admit,finish,{&visit,read_field,publish,attempt}};
    fc_spawn_visit(&list,which,selector);
}
void fc_service_spawns(uint32_t elapsed) {
    fc_visit_spawns(FC_SERVICE_ALL,elapsed,0,0);
}
