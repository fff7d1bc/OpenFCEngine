/* Captain setup shares the aircraft initializer but adds two controllers,
   strategy state and a difficulty-dependent starting army. */
#include "record_setup.h"
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/rewrite_flight.h"
#include "gameplay/ai/sky_captain.h"
#include "gameplay/ai/sky_captain_mode.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/player/vitals.h"
#include "math/native_rng.h"
#include "platform/player_exit.h"
#include "platform/records.h"
#include "resources/game_pool.h"

enum {
    ACTOR=TEST_RECORD(0),PROFILE=TEST_RECORD(0x1000),DEFINITION=TEST_RECORD(0x2000),STATE=TEST_RECORD(0x3000),
    SESSION=TEST_RECORD(0x4000),PLAYER=TEST_RECORD(0x5000),SOURCE=TEST_RECORD(0x6000)
};
enum { AIRCRAFT=1,ALLOCATE,WEAPON,GOAL,RESET,METER,RESTART,UPDATE,FLIGHT,COMMON };
static struct {
    uint32_t events[12],count,change,fail,first,second,weapons;
    uint32_t current,maximum,extra,update,threshold;
} seen;
static jmp_buf failed;

static void record(unsigned event) {
    assert(seen.count<sizeof seen.events/sizeof *seen.events);
    seen.events[seen.count++]=event;
}
_Noreturn void fc_player_fatal(const char *format,...) {
    assert(seen.fail && strstr(format,"Sky Captain"));
    longjmp(failed,1);
}
uint32_t fc_pool_alloc(uint32_t size,uint32_t kind) {
    record(ALLOCATE);
    assert(size==PC_CAPTAIN_BYTES && kind==2);
    return seen.fail?0:STATE;
}
void fc_initialize_aircraft(FcActorMessage message) {
    record(AIRCRAFT);
    assert(message.actor==ACTOR && message.method==FC_ACTOR_INIT_METHOD);
    assert(message.argument==PROFILE);
    seen.extra=message.extra;
    seen.first=fc_get_u16(DEFINITION+PC_AIRCRAFT_DEF_AIM+PC_AIM_FLAGS);
    if (seen.change) fc_set_u32(SESSION+PC_SESSION_LEVEL,8);
}
void fc_init_cadence(uint32_t settings,uint32_t weapon) {
    record(WEAPON);
    assert(seen.weapons<2 && settings==DEFINITION+88+16*seen.weapons);
    assert(weapon==STATE+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_BYTES*seen.weapons);
    if (!seen.weapons) seen.second=fc_get_u16(settings+PC_AIM_FLAGS);
    seen.weapons++;
}
void fc_refresh_captain_goal(uint32_t actor) {
    record(GOAL);
    assert(actor==ACTOR && !fc_get_u32(PC_CAPTAIN_ACTOR));
    assert(fc_get_u32(STATE+PC_ORDER_CPU_COUNTERS)==0xababababu);
    assert(fc_get_u32(STATE+PC_CAPTAIN_HOME)==21);
    assert(fc_get_u32(STATE+PC_CAPTAIN_PLAYER_START+8)==103);
}
void fc_reset_meter(uint32_t meter) {
    record(RESET);
    assert(meter==STATE+PC_CAPTAIN_METER && fc_get_u32(PC_CAPTAIN_ACTOR)==ACTOR);
    for (unsigned i=PC_ORDER_CPU_COUNTERS;i<PC_CAPTAIN_FIRST_WEAPON;i+=4)
        assert(!fc_get_u32(STATE+i));
}
void fc_initialize_meter(uint32_t meter,uint32_t current,uint32_t maximum) {
    record(METER);
    assert(meter==STATE+PC_CAPTAIN_METER);
    seen.current=current;
    seen.maximum=maximum;
}
void fc_restart_captain(uint32_t actor) { assert(actor==ACTOR); record(RESTART); }
void fc_update_captain(uint32_t actor,uint32_t elapsed) {
    assert(actor==ACTOR); record(UPDATE); seen.update=elapsed;
}
void fc_update_aircraft(uint32_t actor,uint32_t elapsed) {
    assert(actor==ACTOR); record(FLIGHT); seen.update=elapsed;
}
uint32_t fc_common_actor_method(FcActorMessage message) {
    assert(message.actor==ACTOR);
    record(COMMON);
    return 17;
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    assert(target==FC_ACTOR_FLIGHT);
    return fc_aircraft_method(message);
}
static void setup(int level) {
    memset(&seen,0,sizeof seen);
    memset(fc_game_pointer(ACTOR),0,0x7000);
    memset(fc_game_pointer(STATE),0xab,PC_CAPTAIN_BYTES);
    fc_set_u32(PC_CAPTAIN_ACTOR,0);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(SESSION+PC_SESSION_LEVEL,level);
    fc_set_u32(SESSION+PC_SESSION_CPU_AIR,19);
    fc_set_u32(PC_PLAYER_ACTORS,PLAYER);
    fc_set_u16(PLAYER+PC_ACTOR_NUMBER,87);
    fc_set_u32(PLAYER+PC_ACTOR_Z,103);
    fc_set_u32(PROFILE+8,DEFINITION);
    fc_set_u8(DEFINITION+84,45);
    fc_set_u8(ACTOR+PC_ACTOR_CLASS,FC_CLASS_CAPTAIN);
    fc_set_u32(ACTOR+PC_ACTOR_X,21);
    fc_set_u16(ACTOR+PC_ACTOR_MAX_HEALTH,400);
    fc_set_u16(ACTOR+PC_ACTOR_HEALTH,349);
    fc_set_u32(ACTOR+PC_AIRCRAFT_SPEED,65536);
}
static FcActorMessage start(void) {
    return fc_actor_message(FC_ACTOR_INIT_METHOD,ACTOR,PROFILE,77);
}
static void levels(void) {
    static const unsigned expected[]={100,100,200,200,300,300,400,400,450,500};
    static const uint32_t events[]={AIRCRAFT,ALLOCATE,WEAPON,WEAPON,GOAL,RESET,METER};
    for (int level=-1;level<=10;level++) {
        setup(level);
        fc_random_seed(17);
        FcRandomState streams;
        fc_seed_streams(&streams,17);
        unsigned l=level<0?0:level>9?9:level;
        uint32_t threshold=expected[l]/2-(fc_draw(&streams.stream[0]).value&63);
        uint32_t policy=fc_draw(&streams.stream[0]).value&1;
        uint32_t ground=l?9-l+(fc_draw(&streams.stream[0]).value&3):0;
        assert(!fc_sky_captain_method(start()));
        assert(seen.count==7 && !memcmp(seen.events,events,sizeof events));
        assert(seen.extra==77 && fc_get_u32(SESSION+PC_SESSION_LEVEL)==l);
        assert(seen.maximum==expected[l]);
        assert(seen.current==((l==6 || l==7)?349:expected[l]));
        assert(fc_get_u16(STATE+PC_CAPTAIN_THRESHOLD)==threshold);
        assert(fc_get_u8(STATE+PC_CAPTAIN_POLICY)==policy);
        assert(fc_get_u8(STATE+PC_CAPTAIN_MODE)==FC_SKY_DEFEND);
        assert(fc_get_u32(SESSION+PC_SESSION_CPU_GROUND)==(ground>=10?10:ground));
        assert(fc_get_u32(SESSION+PC_SESSION_CPU_AIR)==(ground>=10?19:l?10-ground:0));
        assert(!memcmp(fc_random_state(),&streams,sizeof streams));
        const uint32_t weapons[]={ACTOR+PC_AIRCRAFT_CADENCE,STATE+PC_CAPTAIN_FIRST_WEAPON,
                                  STATE+PC_CAPTAIN_SECOND_WEAPON};
        for (unsigned i=0;i<3;i++) {
            assert(fc_get_u8(weapons[i]+PC_CADENCE_FIELD)==4);
            assert(fc_get_u16(weapons[i]+PC_CADENCE_VALUE)==45);
        }
    }
    setup(0);
    seen.change=1;
    fc_sky_captain_method(start());
    assert((seen.first&6)==6 && (seen.second&6)==0 && seen.maximum==450);
    setup(2);
    seen.fail=1;
    if (!setjmp(failed)) {
        fc_sky_captain_method(start());
        abort();
    }
    assert(seen.count==2 && !fc_get_u32(PC_CAPTAIN_ACTOR));
}
static void messages(void) {
    setup(3);
    fc_set_u8(ACTOR+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_WAIT_RESET);
    fc_set_u16(PC_MISSION_DELTA,7);
    fc_set_u16(ACTOR+PC_AIRCRAFT_RESET_TIMER,14);
    fc_sky_captain_method(fc_actor_message(FC_ACTOR_TICK_METHOD,ACTOR,5,0));
    fc_sky_captain_method(fc_actor_message(FC_ACTOR_DEATH_METHOD,ACTOR,0,0));
    assert(!seen.count && fc_get_u16(ACTOR+PC_AIRCRAFT_RESET_TIMER)==7);
    fc_sky_captain_method(fc_actor_message(FC_ACTOR_DEATH_METHOD,ACTOR,0,0));
    assert(seen.count==1 && seen.events[0]==RESTART);
    FcActorImpact impact={.id=0x10057};
    assert(fc_sky_captain_method(fc_impact_message(ACTOR,&impact,0))==17);
    assert(!fc_get_u32(SESSION+PC_SESSION_EVENT));
    fc_set_u16(SOURCE+PC_ACTOR_NUMBER,87);
    FcDamagePacket packet={.source=SOURCE};
    fc_sky_captain_method(fc_packet_message(ACTOR,&packet));
    assert(fc_get_u32(SESSION+PC_SESSION_EVENT)==5);
}
int main(void) {
    assert(fc_test_world_begin());
    levels();
    messages();
    fc_game_storage_end();
    return 0;
}
