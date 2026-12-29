/* Captain setup shares the aircraft initializer but adds two controllers,
   strategy state and a difficulty-dependent starting army. */
#include "player_slots.h"
#include "record_setup.h"
#include <assert.h>
#include "terrain_queries.h"
#include "rendering/models/animation.h"
#include "gameplay/scripts/rewrite_expression.h"
#include <stdlib.h>
#include "gameplay/actors/rewrite_actor_order.h"
#include "flight_queries.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/sky_captain_mode.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/player/vitals.h"
#include "random_check.h"
#include "platform/player_exit.h"
#include "platform/records.h"
#include "resources/game_pool.h"

enum {
    ACTOR=TEST_RECORD(0),PROFILE=TEST_RECORD(0x1000),DEFINITION=TEST_RECORD(0x2000),STATE=TEST_RECORD(0x3000),
    SESSION=TEST_RECORD(0x4000),PLAYER=TEST_RECORD(0x5000),SOURCE=TEST_RECORD(0x6000)
};
enum { AIRCRAFT=1,ALLOCATE,WEAPON,GOAL,RESET,METER,COMMON };
static struct {
    uint32_t events[12],count,change,fail,first,second,weapons;
    uint32_t current,maximum,extra;
} seen;

static void record(unsigned event) {
    assert(seen.count<sizeof seen.events/sizeof *seen.events);
    seen.events[seen.count++]=event;
}
_Noreturn void fc_player_fatal(const char *format,...) {
    assert(seen.fail && strstr(format,"Sky Captain"));
    assert(seen.count==2 && !fc_get_u32(PC_CAPTAIN_ACTOR));
    fc_game_storage_end();
    exit(EXIT_SUCCESS);
}
uint32_t fc_pool_alloc(uint32_t size,uint32_t kind) {
    record(ALLOCATE);
    assert(size==PC_CAPTAIN_BYTES && kind==2);
    return seen.fail?0:STATE;
}
static void check_initializer(FcActorMessage message) {
    record(AIRCRAFT);
    assert(message.actor==ACTOR && message.method==FC_ACTOR_INIT_METHOD);
    assert(message.argument==PROFILE);
    seen.extra=message.extra;
    seen.first=fc_get_u16(DEFINITION+PC_AIRCRAFT_DEF_AIM+PC_AIM_FLAGS);
    if (seen.change) fc_set_u32(SESSION+PC_SESSION_LEVEL,8);
}
void fc_init_cadence(uint32_t settings,uint32_t weapon) {
    if (weapon==ACTOR+PC_AIRCRAFT_CADENCE) {
        assert(settings==DEFINITION+PC_AIRCRAFT_DEF_AIM);
        return;
    }
    record(WEAPON);
    assert(seen.weapons<2 && settings==DEFINITION+88+16*seen.weapons);
    assert(weapon==STATE+PC_CAPTAIN_FIRST_WEAPON+PC_CADENCE_BYTES*seen.weapons);
    if (!seen.weapons) seen.second=fc_get_u16(settings+PC_AIM_FLAGS);
    seen.weapons++;
}
static void check_goal(uint32_t actor) {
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
static uint32_t flat(const volatile uint32_t *p,volatile uint32_t *up,
                     volatile uint32_t *material,volatile uint32_t *support) {
    assert(p && !up && !material && !support);
    return 0;
}
void fc_refresh_injury(uint32_t a,int32_t h) { (void)a; (void)h; abort(); }
void fc_clip_initialize(uint32_t a,uint32_t b,int c,uint32_t d) {
    (void)a; (void)b; (void)c; (void)d; abort();
}
uint32_t fc_clip_step(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    (void)a; (void)b; (void)c; (void)d; abort();
}
void fc_frame_bounds(uint32_t shape,uint32_t frame) { (void)shape; (void)frame; abort(); }
uint32_t fc_run_expression(uint32_t p,uint32_t e,uint32_t initial,uint32_t owner) {
    (void)p; (void)e; (void)initial; (void)owner; abort();
}
uint32_t fc_common_actor_method(FcActorMessage message) {
    assert(message.actor==ACTOR);
    if (message.method==FC_ACTOR_INIT_METHOD) check_initializer(message);
    else record(COMMON);
    return 17;
}
static void setup(int level) {
    memset(&seen,0,sizeof seen);
    memset(fc_game_pointer(ACTOR),0,0x7000);
    memset(fc_game_pointer(STATE),0xab,PC_CAPTAIN_BYTES);
    fc_set_u32(PC_CAPTAIN_ACTOR,0);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(SESSION+PC_SESSION_LEVEL,level);
    fc_set_u32(SESSION+PC_SESSION_CPU_AIR,19);
    fc_test_set_player(0,PLAYER);
    fc_set_u16(PLAYER+PC_ACTOR_NUMBER,87);
    fc_set_u32(PLAYER+PC_ACTOR_Z,103);
    fc_set_u32(PROFILE+8,DEFINITION);
    fc_set_u8(DEFINITION+84,45);
    fc_set_u8(ACTOR+PC_ACTOR_CLASS,FC_CLASS_CAPTAIN);
    fc_set_u32(ACTOR+PC_ACTOR_X,21);
    fc_set_u32(ACTOR+PC_ACTOR_MODEL,SOURCE+256);
    fc_set_u16(DEFINITION+PC_AIRCRAFT_DEF_SPEED,4800);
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
        (void)fc_draw(&streams.stream[0]); /* initial heading */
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
        assert(random_matches(&streams));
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
}
static void messages(void) {
    setup(3);
    memset(fc_game_pointer(STATE),0,PC_CAPTAIN_BYTES);
    fc_set_u32(ACTOR+PC_ACTOR_CAPTAIN_STATE,STATE);
    fc_set_u8(ACTOR+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_WAIT_RESET);
    fc_set_u16(PC_MISSION_DELTA,7);
    fc_set_u16(ACTOR+PC_AIRCRAFT_RESET_TIMER,14);
    fc_sky_captain_method(fc_actor_message(FC_ACTOR_TICK_METHOD,ACTOR,5,0));
    fc_sky_captain_method(fc_actor_message(FC_ACTOR_DEATH_METHOD,ACTOR,0,0));
    assert(!seen.count && fc_get_u16(ACTOR+PC_AIRCRAFT_RESET_TIMER)==7);
    fc_sky_captain_method(fc_actor_message(FC_ACTOR_DEATH_METHOD,ACTOR,0,0));
    assert(!seen.count && fc_get_u32(SESSION+PC_SESSION_EVENT)==9);
    assert(fc_get_u16(ACTOR+PC_ACTOR_HEALTH)==400);
    assert(fc_get_u8(ACTOR+PC_AIRCRAFT_MOVEMENT)==FC_FLIGHT_NORMAL);
    fc_set_u32(SESSION+PC_SESSION_EVENT,0);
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
    fc_test_terrain(flat,NULL,NULL,NULL);
    fc_test_flight(&(FcFlightQueries){.arm=fc_init_cadence,.initial_goal=check_goal});
    levels();
    messages();
    /* The fatal handler checks the final state and exits from C. */
    setup(2);
    seen.fail=1;
    fc_sky_captain_method(start());
    abort();
}
