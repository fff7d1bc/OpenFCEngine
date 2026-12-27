/* The Sky Captain shares aircraft movement, with a second record for
   command decisions, two extra fire controllers and the opponent meter. */
#include "native_flight.h"
#include "rewrite_aircraft_layout.h"
#include "rewrite_flight.h"
#include "sky_captain.h"
#include "sky_captain_mode.h"
#include "gameplay/actors/actor_dispatch_rules.h"
#include "gameplay/actors/native_setupsvc.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/player/vitals.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "platform/player_exit.h"
#include "platform/records.h"
#include "resources/game_pool.h"

enum {
    FIRST_FLAGS=PC_AIRCRAFT_DEF_AIM+PC_AIM_FLAGS,
    OTHER_TEAM=84, SECOND_AIM=88, THIRD_AIM=104,
    SECOND_FLAGS=SECOND_AIM+PC_AIM_FLAGS
};

static uint32_t captain_state(uint32_t actor) {
    return fc_get_u32(actor+PC_ACTOR_CAPTAIN_STATE);
}

static int32_t level(void) {
    return (int32_t)fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_LEVEL);
}

static uint32_t captain_loadout(FcActorMessage message) {
    uint32_t actor=message.actor;
    uint32_t session=fc_get_u32(PC_SESSION);
    fc_set_u32(session+PC_SESSION_EVENT,0);
    if (level()<0) fc_set_u32(session+PC_SESSION_LEVEL,0);
    if (level()>FC_CAPTAIN_LAST_LEVEL) fc_set_u32(session+PC_SESSION_LEVEL,FC_CAPTAIN_LAST_LEVEL);

    uint32_t definition=fc_actor_definition(message);
    uint16_t flags=fc_captain_base_flags(fc_get_u16(definition+FIRST_FLAGS));
    fc_set_u16(definition+FIRST_FLAGS,flags|fc_captain_difficulty(level()).first_bits);
    fc_initialize_aircraft(message);
    uint32_t state=fc_pool_alloc(PC_CAPTAIN_BYTES,2);
    if (!state) fc_player_fatal("Cannot allocate Sky Captain state");
    fc_set_u32(actor+PC_ACTOR_CAPTAIN_STATE,state);

    /* The aircraft initializer can change difficulty and equipment.
       The next two aim records configure the captain's other weapons. */
    flags=fc_captain_base_flags(fc_get_u16(definition+SECOND_FLAGS));
    fc_set_u16(definition+SECOND_FLAGS,flags|fc_captain_difficulty(level()).second_bits);
    fc_init_cadence(definition+SECOND_AIM,state+PC_CAPTAIN_FIRST_WEAPON);
    fc_init_cadence(definition+THIRD_AIM,captain_state(actor)+PC_CAPTAIN_SECOND_WEAPON);
    return definition;
}

static void captain_difficulty(uint32_t actor,uint32_t state) {
    FcCaptainDifficulty difficulty=fc_captain_difficulty(level());
    uint32_t speed=fc_get_u32(actor+PC_AIRCRAFT_SPEED)+difficulty.speed_delta;
    fc_set_u32(actor+PC_AIRCRAFT_SPEED,speed);
    fc_set_u32(state+PC_CAPTAIN_SAVED_SPEED,speed);
    fc_set_u16(state+PC_CAPTAIN_SAVED_STEERING,fc_get_u16(actor+PC_AIRCRAFT_STEERING));
    /* Levels 6 and 7 keep both the initial maximum and current health. */
    if (difficulty.health!=FC_CAPTAIN_UNSCALED) {
        int16_t maximum=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
        FcCaptainHealth health=fc_captain_health(difficulty.health,level(),maximum);
        fc_set_u16(actor+PC_ACTOR_MAX_HEALTH,health.value);
        fc_set_u16(actor+PC_ACTOR_HEALTH,health.value);
    }
}

static void captain_defaults(uint32_t actor,uint32_t state,uint32_t definition) {
    uint32_t draw=fc_random_primary();
    uint32_t maximum=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    fc_set_u16(state+PC_CAPTAIN_THRESHOLD,fc_asr32(maximum,1)-(draw&63));
    uint8_t other=fc_get_u8(definition+OTHER_TEAM);
    fc_set_u8(state+PC_CAPTAIN_OTHER,other);
    fc_set_u8(state+PC_CAPTAIN_SAVED_MOVEMENT,fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT));
    fc_set_u8(state+PC_CAPTAIN_MODE,FC_SKY_DEFEND);
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_CPU_MODE,FC_SKY_DEFEND);
    fc_set_u16(state+PC_CAPTAIN_COUNTDOWN,0);
    uint32_t first=state+PC_CAPTAIN_FIRST_WEAPON,second=state+PC_CAPTAIN_SECOND_WEAPON;
    uint32_t main=actor+PC_AIRCRAFT_CADENCE;
    fc_set_u8(second+PC_CADENCE_FIELD,4);
    fc_set_u8(first+PC_CADENCE_FIELD,4);
    fc_set_u8(main+PC_CADENCE_FIELD,4);
    fc_set_u16(second+PC_CADENCE_VALUE,other);
    fc_set_u16(first+PC_CADENCE_VALUE,fc_get_u16(second+PC_CADENCE_VALUE));
    fc_set_u16(main+PC_CADENCE_VALUE,fc_get_u16(first+PC_CADENCE_VALUE));
    fc_set_u8(state+PC_CAPTAIN_POLICY,fc_random_primary()&1);
}

static void captain_forces(void) {
    uint32_t session=fc_get_u32(PC_SESSION);
    memset(fc_game_pointer(session+PC_SESSION_OUTPOSTS),0,PC_SESSION_EVENT-PC_SESSION_OUTPOSTS);
    uint32_t draw=level()>0?fc_random_primary():0;
    session=fc_get_u32(PC_SESSION);
    FcHomeForces forces=fc_initial_home_forces(level(),draw);
    fc_set_u32(session+PC_SESSION_HOME_QUEUE,forces.ground);
    fc_set_u32(session+PC_SESSION_CPU_GROUND,forces.ground);
    /* A full ground queue leaves the previous air budget intact. */
    if (forces.write_air) {
        fc_set_u32(session+PC_SESSION_HOME_QUEUE+4,forces.air);
        fc_set_u32(session+PC_SESSION_CPU_AIR,forces.air);
    }
    fc_set_u32(session+PC_SESSION_CPU_POINTS,0);
}

static void initialize_captain(FcActorMessage message) {
    uint32_t actor=message.actor;
    uint32_t definition=captain_loadout(message);
    uint32_t state=captain_state(actor);
    captain_difficulty(actor,state);
    captain_defaults(actor,state,definition);
    captain_forces();

    uint32_t player=fc_get_u32(PC_PLAYER_ACTORS);
    memcpy(fc_game_pointer(state+PC_CAPTAIN_HOME),fc_game_pointer(actor+PC_ACTOR_X),12);
    memcpy(fc_game_pointer(state+PC_CAPTAIN_PLAYER_START),fc_game_pointer(player+PC_ACTOR_X),12);
    /* The first goal precedes clearing reservations and publishing the actor. */
    fc_refresh_captain_goal(actor);
    state=captain_state(actor);
    memset(fc_game_pointer(state+PC_ORDER_CPU_COUNTERS),0,PC_CAPTAIN_FIRST_WEAPON-PC_ORDER_CPU_COUNTERS);
    fc_set_u32(PC_CAPTAIN_ACTOR,actor);
    fc_reset_meter(state+PC_CAPTAIN_METER);
    uint32_t current=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH);
    uint32_t maximum=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    fc_initialize_meter(captain_state(actor)+PC_CAPTAIN_METER,current,maximum);
}

static void fly_scatter(uint32_t actor) {
    uint32_t direction=actor+PC_AIRCRAFT_DIRECTION;
    uint32_t goal=actor+PC_AIRCRAFT_GOAL;
    uint32_t x=fc_get_u32(direction);
    uint32_t speed=fc_get_u32(actor+PC_AIRCRAFT_SPEED);
    fc_set_u32(goal,x);
    uint32_t y=fc_get_u32(direction+4);
    fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_FALLING);
    fc_set_u32(goal+4,y);
    fc_set_u32(goal+8,fc_get_u32(direction+8));
    fc_scale_point(fc_game_pointer(goal),speed,FC_SCALE_XYZ);
    /* Each axis consumes a draw, including zero offsets. */
    for (unsigned axis=0;axis<3;++axis) {
        uint32_t kick=fc_flight_bank_kick(fc_random_primary());
        fc_set_u32(actor+PC_AIRCRAFT_BANK+4*axis,kick);
    }
}

static int fly_stop(uint32_t actor) {
    uint8_t movement=fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT);
    switch (fc_flight_stop(movement)) {
    case FC_STOP_FORWARD: return 0;
    case FC_STOP_KEEP_FALLING: return 1;
    case FC_STOP_CHOOSE: break;
    }
    uint8_t type=fc_get_u8(actor+PC_ACTOR_CLASS);
    uint32_t draw=type==FC_CLASS_CAPTAIN?0:fc_random_primary();
    if (fc_flight_stop_scatters(type,draw)) {
        fly_scatter(actor);
        return 1;
    }
    if (fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_CAPTAIN) return 0;
    fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_WAIT_RESET);
    return 1;
}

/* Ordinary aircraft and La Cantina's Sky Fortress share class 9.
   The class 37 handler also delegates individual messages here. */
uint32_t fc_aircraft_method(FcActorMessage message) {
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 308;
    case FC_ACTOR_INIT_METHOD:
        fc_initialize_aircraft(message);
        return 0;
    case FC_ACTOR_TICK_METHOD:
        fc_update_aircraft(message.actor,message.argument);
        return 0;
    case FC_ACTOR_DEATH_METHOD:
        if (fly_stop(message.actor)) return 0;
        break;
    }
    return fc_common_actor_method(message);
}

static void lead_mark(void) {
    uint32_t session=fc_get_u32(PC_SESSION);
    fc_set_u32(session+PC_SESSION_EVENT,5);
}

static void lead_id(uint32_t actor) {
    uint32_t player=fc_get_u32(PC_PLAYER_ACTORS);
    uint32_t source=fc_get_u16(actor+PC_ACTOR_NUMBER);
    if (source==fc_get_u16(player+PC_ACTOR_NUMBER)) lead_mark();
}

/* Sky Captain. For a patrol decision follow the tick through
   fc_update_captain to fc_choose_captain_orders. */
uint32_t fc_sky_captain_method(FcActorMessage message) {
    uint32_t actor=message.actor,payload=message.argument;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 312;
    case FC_ACTOR_INIT_METHOD:
        initialize_captain(message);
        return 0;
    case FC_ACTOR_TICK_METHOD:
        if (fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT)!=FC_AIRCRAFT_WAIT_RESET)
            fc_update_captain(actor,payload);
        return 0;
    case FC_ACTOR_DEATH_METHOD: {
        if (fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT)!=FC_AIRCRAFT_WAIT_RESET) break;
        uint16_t elapsed=fc_get_u16(PC_MISSION_DELTA);
        uint32_t timer=actor+PC_AIRCRAFT_RESET_TIMER;
        fc_set_u16(timer,fc_flight_countdown(fc_get_u16(timer),elapsed));
        if (fc_captain_reset_due(fc_get_u16(timer)))
            fc_restart_captain(actor);
        return 0;
    }
    case FC_HIT_PACKET: {
        uint32_t source=message.packet->source;
        if (source) lead_id(source);
        break;
    }
    case FC_HIT_CONTACT:
        if (payload) lead_id(payload);
        break;
    case FC_HIT_IMPACT:
        /* Impact supplies a full word where other messages use an
           actor's 16-bit identifier. */
        if (message.impact) {
            uint32_t player=fc_get_u32(PC_PLAYER_ACTORS);
            uint32_t id=fc_get_u16(player+PC_ACTOR_NUMBER);
            if (message.impact->id==id) lead_mark();
        }
        break;
    }
    return fc_actor_dispatch(FC_ACTOR_FLIGHT,message);
}
