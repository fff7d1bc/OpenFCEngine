/* Construction, shared goals, and Sky Captain's recovery and strategy clock. */
#include "rendering/models/animation.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/vitals.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "math/native_rng.h"
#include "native_flight.h"
#include "rewrite_flight.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/actors/native_setupsvc.h"
#include "sky_captain.h"
#include "gameplay/combat/cadence.h"
#include "platform/records.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "rewrite_aircraft_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/weapons/rewrite_pickup_layout.h"
#include "math/rewrite_angles.h"
#include "math/normal_table.h"
#include "math/native_geometry.h"

static uint32_t signed_half(uint32_t key) {
    return (uint32_t)(int16_t)fc_get_u16(key);
}

/* Each axis draws before reading its signed radius and origin. */
static void flight_home_axis(uint32_t aircraft,uint32_t limit,uint32_t axis) {
    uint32_t draw=fc_random_primary();
    uint32_t radius=signed_half(aircraft+limit);
    uint32_t origin=fc_get_u32(aircraft+PC_AIRCRAFT_ORIGIN+axis);
    fc_set_u32(aircraft+PC_AIRCRAFT_GOAL+axis,origin+fc_flight_offset(draw,radius));
}
void fc_choose_home_goal(uint32_t aircraft) {
#ifdef FC_TEST_FLIGHT
    fc_test_home_goal(aircraft,0);
#endif
    uint8_t movement=fc_get_u8(aircraft+PC_AIRCRAFT_MOVEMENT);
    if (fc_flight_home_checks_class(movement) && fc_flight_class_roams(fc_get_u8(aircraft+PC_ACTOR_CLASS))) {
        fc_set_u32(aircraft+PC_AIRCRAFT_GOAL+4,fc_get_u32(aircraft+PC_AIRCRAFT_ORIGIN+4));
        flight_home_axis(aircraft,PC_AIRCRAFT_LIMIT_X,0);
        flight_home_axis(aircraft,PC_AIRCRAFT_LIMIT_Z,8);
    }
#ifdef FC_TEST_FLIGHT
    fc_test_home_goal(aircraft,1);
#endif
}

static void flight_initial_movement(uint32_t node,uint32_t source) {
    uint8_t authored=fc_get_u8(source+PC_AIRCRAFT_DEF_MOVEMENT);
    fc_set_u8(node+PC_AIRCRAFT_MOVEMENT,authored);
    uint8_t movement=fc_flight_initial_movement(authored);
    if (movement!=authored) fc_set_u8(node+PC_AIRCRAFT_MOVEMENT,movement);
    fc_set_u8(node+PC_AIRCRAFT_OPTIONS,fc_get_u8(source+PC_AIRCRAFT_DEF_OPTIONS));

    /* Only the pursuit branch reloads a stored halfword. The home
       branch keeps the result of the second conversion. */
    uint32_t pursuit=fc_flight_interval(signed_half(source+PC_AIRCRAFT_DEF_PURSUIT_INTERVAL));
    fc_set_u16(node+PC_AIRCRAFT_PURSUIT_INTERVAL,pursuit);
    uint32_t home=fc_flight_interval(signed_half(source+PC_AIRCRAFT_DEF_HOME_INTERVAL));
    fc_set_u16(node+PC_AIRCRAFT_HOME_INTERVAL,home);
    uint32_t initial=home;
    if (fc_flight_uses_pursuit_interval(fc_get_u8(node+PC_AIRCRAFT_MOVEMENT)))
        initial=fc_get_u16(node+PC_AIRCRAFT_PURSUIT_INTERVAL);
    fc_set_u16(node+PC_AIRCRAFT_MOVEMENT_TIMER,initial);
    fc_set_u16(node+PC_AIRCRAFT_SEARCH_TIMER,UINT16_MAX);
    fc_set_u16(node+PC_AIRCRAFT_RETREAT_TIMER,UINT16_MAX);
}

static void flight_properties(uint32_t node,uint32_t source) {
    fc_set_u32(node+PC_AIRCRAFT_TARGET,0);
    fc_set_u8(node+PC_AIRCRAFT_SEARCH_MODE,fc_get_u8(source+PC_AIRCRAFT_DEF_SEARCH_MODE));
    fc_set_u8(node+PC_AIRCRAFT_SEARCH_FIELD,fc_get_u8(source+PC_AIRCRAFT_DEF_SEARCH_FIELD));
    fc_set_u16(node+PC_AIRCRAFT_SEARCH_VALUE,fc_get_u16(source+PC_AIRCRAFT_DEF_SEARCH_VALUE));
    fc_set_u16(node+PC_AIRCRAFT_PROXIMITY,fc_get_u16(source+PC_AIRCRAFT_DEF_PROXIMITY));
    fc_set_u16(node+PC_AIRCRAFT_SEARCH_RANGE,fc_get_u16(source+PC_AIRCRAFT_DEF_SEARCH_RANGE));
    uint32_t limit_z=signed_half(source+PC_AIRCRAFT_DEF_LIMIT_Z);
    fc_set_u16(node+PC_AIRCRAFT_LIMIT_Z,fc_shift_signed(limit_z,5));
    uint32_t limit_x=signed_half(source+PC_AIRCRAFT_DEF_LIMIT_X);
    fc_set_u16(node+PC_AIRCRAFT_LIMIT_X,fc_shift_signed(limit_x,5));
    fc_set_u16(node+PC_AIRCRAFT_LOWER,fc_get_u16(source+PC_AIRCRAFT_DEF_LOWER));
    fc_set_u16(node+PC_AIRCRAFT_HEIGHT,fc_get_u16(source+PC_AIRCRAFT_DEF_HEIGHT));
    fc_set_u16(node+PC_AIRCRAFT_UPPER,fc_get_u16(source+PC_AIRCRAFT_DEF_UPPER));
    fc_set_u16(node+PC_AIRCRAFT_STEERING,fc_get_u16(source+PC_AIRCRAFT_DEF_STEERING));
    uint32_t raw=signed_half(source+PC_AIRCRAFT_DEF_SPEED);
    uint32_t speed=fc_flight_speed(raw);
    uint8_t options=fc_get_u8(node+PC_AIRCRAFT_OPTIONS);
    fc_set_u32(node+PC_AIRCRAFT_SPEED,speed);
    fc_set_u32(node+PC_AIRCRAFT_NOMINAL_SPEED,fc_shift_signed(speed,8));
    if (options&FC_FLIGHT_SPAWN_OVERRIDE_XZ) {
        fc_set_u32(node+PC_ACTOR_Z,signed_half(source+PC_AIRCRAFT_DEF_SPAWN_Z)<<9);
        fc_set_u32(node+PC_ACTOR_X,signed_half(source+PC_AIRCRAFT_DEF_SPAWN_X)<<9);
    }
}

static void copy_position(uint32_t out,uint32_t in) {
    for (unsigned i=0;i<12;i+=4) fc_set_u32(out+i,fc_get_u32(in+i));
}
static uint32_t flight_support(uint32_t actor) {
    uint32_t floor=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,NULL);
    fc_set_u32(actor+PC_ACTOR_Y,floor+(signed_half(actor+PC_AIRCRAFT_HEIGHT)<<4));
    return floor;
}
static void flight_spawn(uint32_t actor) {
    uint32_t floor=flight_support(actor);
    copy_position(actor+PC_AIRCRAFT_ORIGIN,actor+PC_ACTOR_X);
    if (fc_get_u8(actor+PC_AIRCRAFT_OPTIONS)&FC_FLIGHT_SPAWN_AT_GOAL) {
        fc_choose_home_goal(actor);
        copy_position(actor+PC_ACTOR_X,actor+PC_AIRCRAFT_GOAL);
        floor=flight_support(actor);
    }
    switch (fc_flight_spawn_altitude(fc_get_u8(actor+PC_AIRCRAFT_OPTIONS))) {
    case FC_FLIGHT_AT_HEIGHT: break;
    case FC_FLIGHT_ABOVE_HEIGHT:
        fc_set_u32(actor+PC_ACTOR_Y,fc_get_u32(actor+PC_ACTOR_Y)+FC_FLIGHT_EXTRA_HEIGHT);
        break;
    case FC_FLIGHT_ON_FLOOR: {
        uint32_t clearance=signed_half(actor+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
        fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_RISING);
        fc_set_u32(actor+PC_ACTOR_Y,floor+clearance);
        break;
    }
    }
}

void fc_initialize_aircraft(FcActorMessage message) {
    uint32_t actor=message.actor;
    fc_common_actor_method(message);
    uint32_t source=fc_actor_definition(message);
    fc_init_cadence(source+PC_AIRCRAFT_DEF_AIM,actor+PC_AIRCRAFT_CADENCE);
    flight_initial_movement(actor,source);
    flight_properties(actor,source);
    flight_spawn(actor);

    /* Draw the heading before choosing the next goal, even when the
       aircraft spawned at an earlier home selection. */
    for (unsigned i=0;i<12;i+=4) fc_set_u32(actor+PC_AIRCRAFT_BANK+i,0);
    uint32_t sine,cosine;
    fc_sincos(fc_random_primary()&4095,pc_quarter_wave(),&sine,&cosine);
    fc_set_u32(actor+PC_AIRCRAFT_DIRECTION+4,0);
    fc_set_u32(actor+PC_AIRCRAFT_DIRECTION+8,cosine);
    fc_set_u32(actor+PC_AIRCRAFT_DIRECTION,sine);
    fc_orientation(FC_FORWARD,fc_game_pointer(actor+PC_AIRCRAFT_DIRECTION),NULL,
                   fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    fc_choose_home_goal(actor);

    uint32_t middle=signed_half(actor+PC_AIRCRAFT_HEIGHT);
    uint32_t upper=signed_half(actor+PC_AIRCRAFT_UPPER)-middle;
    uint32_t lower=middle-signed_half(actor+PC_AIRCRAFT_LOWER);
    fc_set_u32(actor+PC_AIRCRAFT_UPPER_SCALE,fc_flight_reciprocal(upper));
    fc_set_u32(actor+PC_AIRCRAFT_LOWER_SCALE,fc_flight_reciprocal(lower));
    uint32_t clip=fc_get_u32(fc_get_u32(actor+PC_ACTOR_MODEL)+16);
    if (clip) fc_clip_initialize(clip,actor+PC_AIRCRAFT_ANIMATION,1,0);
}

static uint32_t captain_state(uint32_t actor) {
    return fc_get_u32(actor+PC_ACTOR_CAPTAIN_STATE);
}
static void recovery_threshold(uint32_t actor) {
    uint32_t word=fc_random_primary();
    uint32_t half=fc_shift_signed(signed_half(actor+PC_ACTOR_MAX_HEALTH),1);
    fc_set_u16(captain_state(actor)+PC_CAPTAIN_THRESHOLD,half-(word&63));
}
static void restore_motion(uint32_t actor,uint32_t state) {
    fc_set_u32(actor+PC_AIRCRAFT_SPEED,fc_get_u32(state+PC_CAPTAIN_SAVED_SPEED));
    fc_set_u16(actor+PC_AIRCRAFT_STEERING,fc_get_u16(state+PC_CAPTAIN_SAVED_STEERING));
}

void fc_restart_captain(uint32_t actor) {
    fc_set_u16(actor+PC_ACTOR_HEALTH,fc_get_u16(actor+PC_ACTOR_MAX_HEALTH));
    recovery_threshold(actor);
    uint8_t status=fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND);
    uint32_t state=captain_state(actor);
    fc_set_u8(actor+PC_ACTOR_DAMAGE_KIND,status&15);
    restore_motion(actor,state);
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_RISING);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags&0xfdffffca);
    fc_set_u16(state+PC_CAPTAIN_COUNTDOWN,0);
    fc_set_captain_aim(actor,0);
    fc_set_u8(captain_state(actor)+PC_CAPTAIN_MODE,FC_SKY_PATROL);
    fc_refresh_captain_goal(actor);

    uint32_t sine,cosine;
    fc_sincos(fc_random_primary()&4095,pc_quarter_wave(),&sine,&cosine);
    fc_set_u32(actor+PC_AIRCRAFT_DIRECTION+8,cosine);
    fc_set_u32(actor+PC_AIRCRAFT_DIRECTION,sine);
    fc_set_u32(actor+PC_AIRCRAFT_DIRECTION+4,0);
    fc_set_u32(actor+PC_AIRCRAFT_BANK,0);
    uint32_t x=fc_get_u32(actor+PC_AIRCRAFT_ORIGIN);
    fc_set_u32(actor+PC_AIRCRAFT_BANK+4,0);
    fc_set_u32(actor+PC_ACTOR_X,x);
    fc_set_u32(actor+PC_AIRCRAFT_BANK+8,0);
    fc_set_u32(actor+PC_ACTOR_Y,fc_get_u32(actor+PC_AIRCRAFT_ORIGIN+4));
    fc_set_u32(actor+PC_ACTOR_Z,fc_get_u32(actor+PC_AIRCRAFT_ORIGIN+8));
    fc_orientation(FC_FORWARD,fc_game_pointer(actor+PC_AIRCRAFT_DIRECTION),NULL,
                   fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,fc_get_u8(captain_state(actor)+PC_CAPTAIN_SAVED_MOVEMENT));
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_EVENT,9);
}

void fc_restore_captain_health(uint32_t actor) {
    uint16_t maximum=fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    uint32_t previous=signed_half(actor+PC_ACTOR_HEALTH);
    fc_set_u16(actor+PC_ACTOR_HEALTH,maximum);
    if (fc_get_u8(actor+PC_ACTOR_BANDS) && !(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS))
        fc_refresh_injury(actor,previous);
    recovery_threshold(actor);
    fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
    fc_refresh_captain_goal(actor);
    fc_set_u16(captain_state(actor)+PC_CAPTAIN_COUNTDOWN,0);
    restore_motion(actor,captain_state(actor));
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_EVENT,4);
}

/* Zero still waits. Expiry replaces the old countdown with a fresh
   interval. The overrun is discarded. */
static void advance_strategy_clock(uint32_t actor,uint32_t elapsed) {
    uint32_t timer=captain_state(actor)+PC_CAPTAIN_COUNTDOWN;
    fc_set_u16(timer,fc_flight_countdown(fc_get_u16(timer),elapsed));
    uint32_t state=captain_state(actor);
    if (!fc_flight_due(fc_get_u16(state+PC_CAPTAIN_COUNTDOWN))) return;
    uint32_t difficulty=fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_LEVEL);
    uint8_t mode=fc_get_u8(state+PC_CAPTAIN_MODE);
    uint32_t base=fc_flight_cooldown(difficulty);
    FcFlightReload reload=fc_flight_reload(base,mode,fc_random_primary());
    fc_set_u16(captain_state(actor)+PC_CAPTAIN_COUNTDOWN,reload.delay);
    fc_choose_captain_orders(actor);
}

/* The first turn toward home boosts speed and restores the team
   selector. Later redirects only adjust coordinates and steering. */
static void begin_return(uint32_t actor,uint32_t home) {
    fc_set_u32(actor+PC_AIRCRAFT_GOAL,fc_get_u32(home));
    fc_set_u32(actor+PC_AIRCRAFT_GOAL+4,fc_get_u32(home+4));
    uint32_t z=fc_get_u32(home+8);
    fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
    fc_set_u32(actor+PC_AIRCRAFT_GOAL+8,z);
    uint32_t world=fc_get_u32(PC_SESSION);
    uint32_t speed=fc_get_u32(actor+PC_AIRCRAFT_SPEED);
    unsigned shift=fc_flight_boost(fc_get_u32(world+PC_SESSION_LEVEL))&31;
    fc_set_u32(actor+PC_AIRCRAFT_SPEED,speed+fc_shift_signed(speed,shift));
    fc_set_captain_aim(actor,0);
}

/* Resolve ties in roster order. Only a live health pickup can win. */
typedef struct { uint32_t actor,distance; } RecoveryPickup;
static RecoveryPickup nearest_pickup(uint32_t aircraft) {
    RecoveryPickup best={0};
    for (uint32_t p=fc_get_u32(PC_ACTOR_HEAD);p;p=fc_get_u32(p+PC_ACTOR_NEXT)) {
        if (!fc_get_u32(p+PC_ACTOR_ID) || fc_get_u8(p+PC_ACTOR_CLASS)!=16 ||
            !(fc_get_u32(p+PC_PICKUP_PAYLOAD)&FC_PICKUP_HEALTH)) continue;
        uint32_t x=fc_get_u32(aircraft+PC_ACTOR_X);
        uint32_t px=fc_get_u32(p+PC_ACTOR_X);
        uint32_t pz=fc_get_u32(p+PC_ACTOR_Z);
        uint32_t z=fc_get_u32(aircraft+PC_ACTOR_Z);
        uint32_t score=fc_flight_range(x-px,z-pz).range;
        if (!best.actor || (int32_t)score<(int32_t)best.distance) best=(RecoveryPickup){p,score};
    }
    return best;
}
static FcFlightRecovery recovery_goal(uint32_t actor,uint32_t home) {
    uint32_t dx=fc_get_u32(actor+PC_ACTOR_X)-fc_get_u32(home);
    uint32_t dz=fc_get_u32(actor+PC_ACTOR_Z)-fc_get_u32(home+8);
    uint32_t distance=fc_flight_range(dx,dz).range;
    if (fc_flight_at_home(distance)) {
        fc_restore_captain_health(actor);
        return FC_FLIGHT_HEAL;
    }
    uint8_t movement=fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT);
    if (movement==FC_FLIGHT_NORMAL) {
        begin_return(actor,home);
        return FC_FLIGHT_GO_HOME;
    }
    if (movement!=FC_FLIGHT_RETURNING) return FC_FLIGHT_KEEP_GOAL;
    RecoveryPickup pickup=nearest_pickup(actor);
    FcFlightApproach approach=fc_flight_approach(distance,pickup.actor!=0,pickup.distance);
    if (approach.check_steering) {
        uint16_t steering=fc_get_u16(captain_state(actor)+PC_CAPTAIN_SAVED_STEERING);
        if (fc_get_u16(actor+PC_AIRCRAFT_STEERING)==steering)
            fc_set_u16(actor+PC_AIRCRAFT_STEERING,steering*4);
    }
    if (approach.action==FC_FLIGHT_HEAL) {
        if (fc_get_u32(pickup.actor+PC_PICKUP_PAYLOAD)&FC_PICKUP_ONCE) fc_retire_actor(pickup.actor);
        fc_restore_captain_health(actor);
    } else if (approach.action!=FC_FLIGHT_KEEP_GOAL) {
        uint32_t source=approach.action==FC_FLIGHT_SEEK_PICKUP?
            pickup.actor+PC_ACTOR_X:captain_state(actor)+PC_CAPTAIN_HOME;
        copy_position(actor+PC_AIRCRAFT_GOAL,source);
    }
    return approach.action;
}

void fc_update_captain(uint32_t actor,uint32_t elapsed) {
    /* The HUD sees incoming health even if the captain heals this tick. */
    uint32_t health=signed_half(actor+PC_ACTOR_HEALTH);
    fc_set_u32(captain_state(actor)+PC_CAPTAIN_HUD_HEALTH,health);
    uint32_t state=captain_state(actor);
    uint8_t mode=fc_get_u8(state+PC_CAPTAIN_MODE);
    uint32_t threshold=fc_flight_threshold(signed_half(state+PC_CAPTAIN_THRESHOLD),mode);
    FcFlightRecovery action=FC_FLIGHT_KEEP_GOAL;
    if ((int32_t)signed_half(actor+PC_ACTOR_HEALTH)<(int32_t)threshold)
        action=recovery_goal(actor,state+PC_CAPTAIN_HOME);
    if (fc_flight_service_strategy(action)) advance_strategy_clock(actor,elapsed);

    /* Each controller can replace the state link seen by the next. */
    for (unsigned i=0;i<2;i++) {
        unsigned offset=i?PC_CAPTAIN_SECOND_WEAPON:PC_CAPTAIN_FIRST_WEAPON;
        uint32_t weapon=captain_state(actor)+offset;
        fc_update_cadence(weapon,elapsed,actor,0,1);
    }
    fc_update_aircraft(actor,elapsed);
}
