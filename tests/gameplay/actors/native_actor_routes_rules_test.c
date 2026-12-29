/* Route class 80 through its real method. Observe the shared fallback
   and check that a preset changes only the third byte of its settings. */
#include <assert.h>
#include <stdio.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "route_queries.h"
#include "gameplay/scripts/actor_inbox.h"

enum { GUIDE=0x10000, ORDER=0x10200, DEFINITION=0x10300, BUNDLE=0x10400,
       ROUTE=GUIDE+PC_CENTER_ROUTE, SETTINGS=GUIDE+PC_CENTER_SETTINGS };
static uint8_t bytes[2048],globals[8192];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={bytes,sizeof bytes}, [PC_ACTIVATION_CENTER>>16]={globals,sizeof globals}
};
static uint32_t method,common,starts,steps;
uint32_t fc_common_actor_method(FcActorMessage message) {
    assert(message.actor==GUIDE && message.method==method);
    if (method==5) assert(fc_get_u32(PC_ACTIVATION_CENTER)!=GUIDE);
    ++common;
    return 17;
}
static void start_route(uint32_t cfg,uint32_t route,uint32_t graph,uint32_t actor) {
    assert(cfg==DEFINITION+36 && route==ROUTE && graph==73 && actor==GUIDE);
    assert(fc_get_u32(SETTINGS)==0x12345678);
    ++starts;
}
uint32_t fc_run_expression(uint32_t p,uint32_t e,uint32_t v,uint32_t a) {
    (void)p; (void)e; (void)v; (void)a; assert(0); return 0;
}
void fc_stop_actor_sound(int sound) { (void)sound; assert(0); }
static uint32_t update_route(uint32_t route,uint32_t elapsed,uint32_t actor) {
    assert(route==ROUTE && elapsed==ORDER && actor==GUIDE);
    assert(fc_get_u32(SETTINGS)==0x12ab5678);
    assert(fc_get_u16(pc_inbox_slot(GUIDE,0))==0x7305);
    assert(!fc_get_u8(pc_inbox_slot(GUIDE,1)));
    fc_set_u32(GUIDE+PC_ACTOR_Z,101);
    fc_set_u8(ROUTE+PC_ROUTE_FLAGS,64);
    ++steps;
    return 1;
}

static void check_center(uint32_t code) {
    method=code;
    common=0;
    uint32_t result=fc_activation_center_method(fc_actor_message(method,GUIDE,ORDER,0));
    switch (method) {
    case 1: assert(result==288 && !common); break;
    case 2:
        assert(!result && common==1 && starts==1);
        assert(fc_get_u32(PC_ACTIVATION_CENTER)==GUIDE);
        break;
    case 3: case 4: case 10: case 11: case 13: case 14:
        assert(!result && !common);
        break;
    case 6:
        assert(!result && !common && steps==1);
        assert(!fc_get_u32(PC_ACTIVATION_CENTER) && fc_get_u32(GUIDE+PC_ACTOR_CENTER_Z)==101);
        break;
    default: assert(result==17 && common==1);
    }
}

int main(void) {
    fc_test_routes((FcRouteHooks){ .start=start_route, .update=update_route });
    fc_set_u32(ORDER+4,BUNDLE);
    fc_set_u32(ORDER+8,DEFINITION);
    fc_set_u32(BUNDLE+24,73);
    fc_set_u32(DEFINITION+56,0x12345678);
    fc_set_u16(pc_inbox_slot(GUIDE,0),0x8973);
    fc_set_u16(pc_inbox_slot(GUIDE,1),0x7305);
    fc_set_u16(pc_inbox_slot(GUIDE,2),0xab73);
    for (uint32_t i=0;i<=UINT16_MAX;i++) {
        if (i==6) fc_set_u32(PC_ACTIVATION_CENTER,GUIDE);
        check_center(i);
        check_center(i|0x10000u);
        check_center(i|0x80000000u);
        check_center(i|0xffff0000u);
    }
    puts("262144 activation center messages");
}
