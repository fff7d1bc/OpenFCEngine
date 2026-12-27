/* Ordinary aircraft and Sky Captain share steering, travel and landing. */
#include "gameplay/weapons/impact.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/combat/actor_search.h"
#include "rendering/models/animation.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/vitals.h"
#include "rendering/models/native_packed.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "math/native_bank.h"
#include "math/native_rng.h"
#include "native_combat.h"
#include "native_cadence.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "gameplay/combat/cadence.h"
#include "platform/records.h"
#include "math/normal_table.h"
#include "math/native_geometry.h"
#include "gameplay/ai/rewrite_flight.h"

static uint32_t signed_half(uint32_t key) {
    return (uint32_t)(int16_t)fc_get_u16(key);
}

static void normalize_direction(uint32_t key) {
    uint32_t *direction=fc_game_pointer(key);
    FcVector v={direction[0],direction[1],direction[2]};
    if (fc_normalize(&v,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)))) {
        direction[0]=v.x;
        direction[1]=v.y;
        direction[2]=v.z;
    }
}

/* Search and pursuit expire independently, strictly below zero. */
static bool elapsed_timer(uint32_t timer,uint32_t elapsed) {
    fc_set_u16(timer,fc_flight_countdown(fc_get_u16(timer),elapsed));
    return fc_flight_due(fc_get_u16(timer));
}

static void search(uint32_t actor) {
    uint32_t word=fc_random_primary();
    fc_set_u16(actor+PC_AIRCRAFT_SEARCH_TIMER,fc_flight_search_delay(word));
    uint32_t range=signed_half(actor+PC_AIRCRAFT_SEARCH_RANGE)<<4;
    uint32_t value=signed_half(actor+PC_AIRCRAFT_SEARCH_VALUE);
    uint8_t mode=fc_get_u8(actor+PC_AIRCRAFT_SEARCH_MODE);
    uint8_t field=fc_get_u8(actor+PC_AIRCRAFT_SEARCH_FIELD);
    uint32_t target=fc_find_target(actor,(FcTargetQuery){field,value,mode,range,0xffff0000u,0});
    fc_set_u32(actor+PC_AIRCRAFT_TARGET,target);
    if (target) fc_set_u32(actor+PC_AIRCRAFT_TARGET_ID,fc_get_u32(target+PC_ACTOR_ID));
}

static void retarget(uint32_t actor,uint32_t elapsed) {
    if (elapsed_timer(actor+PC_AIRCRAFT_SEARCH_TIMER,elapsed)) search(actor);
    /* Home selection sees the recycled slot before its pointer clears.
       Keep the full saved ID until the next successful search. */
    uint32_t target=fc_get_u32(actor+PC_AIRCRAFT_TARGET);
    if (target) {
        uint32_t saved=fc_get_u32(actor+PC_AIRCRAFT_TARGET_ID);
        if (!fc_cadence_same_generation(fc_get_u32(target+PC_ACTOR_ID),saved)) {
            fc_choose_home_goal(actor);
            fc_set_u32(actor+PC_AIRCRAFT_TARGET,0);
        }
    }

    /* A lost target and expired pursuit can select two home goals. */
    if (!fc_flight_cycles(fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT))) return;
    if (!elapsed_timer(actor+PC_AIRCRAFT_MOVEMENT_TIMER,elapsed)) return;
    uint16_t interval;
    if (fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT)==FC_FLIGHT_NORMAL) {
        fc_choose_home_goal(actor);
        fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
        interval=fc_get_u16(actor+PC_AIRCRAFT_HOME_INTERVAL);
    } else {
        fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
        interval=fc_get_u16(actor+PC_AIRCRAFT_PURSUIT_INTERVAL);
    }
    fc_set_u16(actor+PC_AIRCRAFT_MOVEMENT_TIMER,fc_flight_delay(interval,fc_random_primary()));
}

static void load_position(uint32_t out[3],uint32_t origin) {
    for (unsigned i=0;i<3;i++) out[i]=fc_get_u32(origin+4*i);
}
static void choose_destination(uint32_t actor,uint8_t movement,uint32_t out[3]) {
    if (movement!=FC_FLIGHT_NORMAL) {
        /* Definitions remap mode 2 to returning. Live states 3 through
           5 are handled separately. Use the stored goal for malformed
           movement values as well, avoiding uninitialized coordinates. */
        load_position(out,actor+PC_AIRCRAFT_GOAL);
        return;
    }
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
    if (kind!=FC_CLASS_CAPTAIN) {
        FcFlightAxis x=fc_flight_axis(fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_AIRCRAFT_ORIGIN));
        FcFlightAxis z=fc_flight_axis(fc_get_u32(actor+PC_ACTOR_Z),fc_get_u32(actor+PC_AIRCRAFT_ORIGIN+8));
        if (!fc_flight_within(x,(int16_t)fc_get_u16(actor+PC_AIRCRAFT_LIMIT_X)) ||
            !fc_flight_within(z,(int16_t)fc_get_u16(actor+PC_AIRCRAFT_LIMIT_Z))) {
            fc_choose_home_goal(actor);
            load_position(out,actor+PC_AIRCRAFT_GOAL);
            if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN) return;
            fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
            fc_set_u16(actor+PC_AIRCRAFT_MOVEMENT_TIMER,fc_flight_outside_delay(fc_random_primary()));
            return;
        }
    }
    uint32_t target=fc_get_u32(actor+PC_AIRCRAFT_TARGET);
    enum FcFlightGoal goal=fc_flight_goal(kind,target!=0);
    load_position(out,goal==FC_FLIGHT_TARGET?target+PC_ACTOR_X:actor+PC_AIRCRAFT_GOAL);
    if (goal==FC_FLIGHT_ORPHAN) {
        fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
        int16_t interval=(int16_t)fc_get_u16(actor+PC_AIRCRAFT_HOME_INTERVAL);
        fc_set_u16(actor+PC_AIRCRAFT_MOVEMENT_TIMER,fc_flight_orphan_delay(interval));
    }
}

/* Keep the highest magnitude bit at 15. This power-of-two adjustment
   precedes steering and pitch clamping. Exact normalization comes later. */
static void cap_vector(volatile uint32_t vector[3]) {
    FcVector input={vector[0],vector[1],vector[2]};
    uint32_t distance=fc_distance_value(fc_distance3(input));
    unsigned bit=fc_bit_index(distance);
    bool right=(int32_t)bit>15;
    unsigned shift=(right?bit-15:15-bit)&31;
    for (unsigned i=0;i<3;i++) {
        uint32_t value=vector[i];
        vector[i]=right?fc_shift_signed(value,shift):value<<shift;
    }
}
static uint32_t steer_horizontal(uint32_t actor,uint32_t elapsed,const uint32_t target[3],
                                 uint32_t command[3]) {
    uint32_t position=actor+PC_ACTOR_X;
    for (unsigned i=0;i<3;i++) command[i]=target[i]-fc_get_u32(position+4*i);
    uint32_t distance=fc_ground_distance(target,fc_game_pointer(position));
    bool ordinary=fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_CAPTAIN;
    uint32_t timer=actor+PC_AIRCRAFT_RETREAT_TIMER;
    if (ordinary) {
        uint16_t left=fc_get_u16(timer);
        if ((int16_t)left>0) fc_set_u16(timer,left-elapsed);
    }
    int32_t proximity=(int32_t)signed_half(actor+PC_AIRCRAFT_PROXIMITY);
    if ((int32_t)fc_asr32(distance,4)<proximity || (int32_t)signed_half(timer)>0) {
        command[0]=0u-command[0];
        command[2]=0u-command[2];
        if (ordinary && (int32_t)signed_half(timer)<=0)
            fc_set_u16(timer,(fc_random_primary()&127)+150);
    }
    command[1]=0;
#ifdef FC_TEST_STEERING
    fc_test_flight_vector(actor,target,command,0);
#endif
    cap_vector(command);
    uint32_t steering=fc_asr32(signed_half(actor+PC_AIRCRAFT_STEERING)*elapsed,3);
    uint32_t ground=fc_flight_height(position);
    uint32_t floor=ground+(signed_half(actor+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4);
    fc_scale_point(command,steering,FC_SCALE_XYZ);
    return floor;
}

static uint32_t vertical_correction(uint32_t actor,uint32_t floor) {
    int16_t height=(int16_t)fc_get_u16(actor+PC_AIRCRAFT_HEIGHT);
    FcFlightBand band=fc_flight_band(floor,height,fc_get_u32(actor+PC_ACTOR_Y));
    uint32_t limit=band.lower?PC_AIRCRAFT_LOWER:PC_AIRCRAFT_UPPER;
    FcFlightCorrection lift=fc_flight_correction(band,(int16_t)fc_get_u16(actor+limit));
    if (lift.fixed_lift) return (uint32_t)lift.fixed_lift;
    uint32_t scale=fc_get_u32(actor+(band.lower?PC_AIRCRAFT_LOWER_SCALE:PC_AIRCRAFT_UPPER_SCALE));
    return fc_flight_slope(fc_fixed_product(scale,lift.error));
}

static void update_direction(uint32_t actor,uint32_t command[3]) {
    uint32_t bank=actor+PC_AIRCRAFT_BANK;
    fc_smooth_vector_history(command,fc_game_pointer(bank));
    uint32_t damped=fc_flight_bank_y(fc_get_u32(bank+4));
    fc_set_u32(bank+4,damped);
    uint32_t direction=actor+PC_AIRCRAFT_DIRECTION;
    fc_set_u32(direction,fc_get_u32(direction)+command[0]);
    FcFlightTilt tilt=fc_flight_tilt(fc_get_u32(direction+4),command[1]);
    fc_set_u32(direction+8,fc_get_u32(direction+8)+command[2]);
    fc_set_u32(direction+4,tilt.damped);
    cap_vector(fc_game_pointer(direction));
#ifdef FC_TEST_STEERING
    fc_test_flight_vector(actor,NULL,command,1);
#endif
    FcFlightPitch pitch=fc_flight_pitch((int32_t)fc_get_u32(direction+4));
    fc_set_u32(direction+4,(uint32_t)pitch.value);
    normalize_direction(direction);
}

/* Read Z direction before publishing Y. Ground clearance can raise Y
   again after horizontal travel. Service the gun with the previous pose. */
static void travel(uint32_t actor,uint32_t elapsed,uint32_t floor,uint32_t up[3]) {
    uint32_t previous_up=fc_get_u32(actor+PC_AIRCRAFT_UP_Y);
    uint32_t speed=fc_get_u32(actor+PC_AIRCRAFT_SPEED);
    uint32_t advance=fc_flight_cruise(previous_up,speed,elapsed);
    uint32_t direction=actor+PC_AIRCRAFT_DIRECTION;
    uint32_t x=fc_get_u32(direction);
    fc_set_u32(actor+PC_ACTOR_X,fc_get_u32(actor+PC_ACTOR_X)+fc_fixed_product(x,advance));
    uint32_t y=fc_get_u32(actor+PC_ACTOR_Y)+fc_fixed_product(fc_get_u32(direction+4),advance);
    uint32_t z=fc_get_u32(direction+8);
    fc_set_u32(actor+PC_ACTOR_Y,y);
    z=fc_get_u32(actor+PC_ACTOR_Z)+fc_fixed_product(z,advance);
    y=fc_get_u32(actor+PC_ACTOR_Y);
    fc_set_u32(actor+PC_ACTOR_Z,z);
    if ((int32_t)y<(int32_t)floor) fc_set_u32(actor+PC_ACTOR_Y,floor);

    if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN ||
        fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT)==FC_FLIGHT_NORMAL) {
        uint32_t weapon=actor+PC_AIRCRAFT_CADENCE;
        if (fc_get_u32(weapon+PC_CADENCE_CONFIG))
            fc_update_cadence(weapon,elapsed,actor,0,1);
    }
    up[1]=fc_get_u32(actor+PC_AIRCRAFT_BANK+4)+0x2000;
    up[0]=fc_get_u32(actor+PC_AIRCRAFT_BANK);
    up[2]=fc_get_u32(actor+PC_AIRCRAFT_BANK+8);
}

static void publish_pose(uint32_t actor,const uint32_t up[3]) {
    uint32_t basis=actor+PC_ACTOR_BASIS;
#ifdef FC_TEST_STEERING
    fc_test_flight_up(actor,up);
#endif
    fc_orientation(FC_FORWARD_UP,fc_game_pointer(actor+PC_AIRCRAFT_DIRECTION),up,fc_game_pointer(basis),fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    uint32_t frame=signed_half(actor+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    uint32_t shape=boxes+(frame<<PC_BOX_POSE_SHIFT)+PC_BOX_FIRST;
    fc_model_point(fc_game_pointer(basis),fc_game_pointer(shape),fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static void captain_landing(uint32_t actor) {
    uint16_t level=fc_get_u16(fc_get_u32(PC_SESSION)+PC_SESSION_LEVEL);
    fc_set_u16(actor+PC_ACTOR_HEALTH,fc_get_u16(actor+PC_ACTOR_MAX_HEALTH));
    uint8_t bands=fc_get_u8(actor+PC_ACTOR_BANDS);
    fc_set_u16(actor+PC_AIRCRAFT_RESET_TIMER,fc_flight_landing_delay(level));
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)|0x35;
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
    if (bands && !(flags&0x40000)) fc_refresh_injury(actor,0);

    uint8_t channels=fc_impact_damage_mask(fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND));
    bands=fc_get_u8(actor+PC_ACTOR_BANDS);
    fc_set_u16(actor+PC_ACTOR_HEALTH,65535);
    fc_emit_impact(bands,actor,NULL,channels,FC_IMPACT_VARIANT_MODE);
    uint32_t state=fc_get_u32(actor+PC_ACTOR_CAPTAIN_STATE);
    if (!fc_get_u32(state+0x48)) fc_set_u32(state+0x48,fc_get_u32(PC_MISSION_CLOCK));
    state=fc_get_u32(actor+PC_ACTOR_CAPTAIN_STATE);
    fc_set_u16(state+0x3e,fc_get_u16(state+0x3e)+1);
    uint32_t killer=fc_get_u32(actor+PC_ACTOR_KILLER);
    if (killer) {
        uint32_t source=fc_find_actor_by_id(killer&0x3fffffff);
        if (source) {
            uint32_t player=fc_get_u32(PC_PLAYER_ACTORS);
            if (player && (fc_get_u16(source+PC_ACTOR_NUMBER)&0x3fff)==fc_get_u16(player+PC_ACTOR_NUMBER)) {
                uint32_t pilot=fc_get_u32(player+PC_ACTOR_PLAYER);
                fc_set_u16(pilot+0x14,fc_get_u16(pilot+0x14)+1);
            }
        }
    }
    uint32_t script=fc_get_u32(actor+PC_ACTOR_RETIRE_SCRIPT);
    if (script) fc_run_expression(script,0,UINT32_MAX,actor);
}

static bool fall(uint32_t actor,uint32_t elapsed,uint32_t up[3]) {
    uint32_t position=actor+PC_ACTOR_X;
    uint32_t ground=fc_floor_height(fc_game_pointer(position),NULL,NULL,NULL);
    uint32_t floor=fc_asr32(fc_get_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS),1)+ground;
    if ((int32_t)fc_get_u32(actor+PC_ACTOR_Y)<=(int32_t)floor) {
        if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN) captain_landing(actor);
        fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_WAIT_RESET);
        return false;
    }
    uint32_t bank=actor+PC_AIRCRAFT_BANK,goal=actor+PC_AIRCRAFT_GOAL;
    fc_step(fc_game_pointer(bank),fc_game_pointer(goal),0xfffffc00u,fc_game_pointer(bank),FC_STEP_COARSE);
    uint32_t draw=fc_random_primary();
    fc_set_u32(bank+4,fc_get_u32(bank+4)+((3u-(draw&15))<<9));
    uint32_t speed=elapsed<<8;
    fc_step(fc_game_pointer(goal),fc_game_pointer(bank),speed,fc_game_pointer(goal),FC_STEP_COARSE);
    fc_step(fc_game_pointer(position),fc_game_pointer(goal),speed,fc_game_pointer(position),FC_STEP_COARSE);

    load_position(up,actor+PC_ACTOR_BASIS+12);
    up[1]+=0x2000;
    uint32_t direction=actor+PC_AIRCRAFT_DIRECTION;
    uint32_t x=fc_get_u32(goal);
    uint32_t y=fc_get_u32(goal+4);
    fc_set_u32(direction,x);
    uint32_t z=fc_get_u32(goal+8);
    fc_set_u32(direction+4,y);
    fc_set_u32(direction+8,z);
    normalize_direction(direction);
    return true;
}

static void rise(uint32_t actor,uint32_t elapsed) {
    uint32_t advance=fc_asr32(fc_get_u32(actor+PC_AIRCRAFT_SPEED)*elapsed,9);
    fc_set_u32(actor+PC_ACTOR_Y,fc_get_u32(actor+PC_ACTOR_Y)+advance);
    uint32_t ground=fc_flight_height(actor+PC_ACTOR_X);
    uint32_t clearance=signed_half(actor+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
    uint32_t relative=fc_get_u32(actor+PC_ACTOR_Y)-clearance-ground;
    uint32_t height=signed_half(actor+PC_AIRCRAFT_HEIGHT)<<4;
    if ((int32_t)relative>(int32_t)height)
        fc_set_u8(actor+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
}

void fc_update_aircraft(uint32_t actor,uint32_t elapsed) {
#ifdef FC_TEST_FLIGHT
    fc_test_aircraft_step(actor,elapsed);
#endif
    uint32_t model=actor+PC_ACTOR_MODEL;
    if (fc_get_u32(fc_get_u32(model)+PC_MODEL_CLIPS)) {
        fc_clip_step(actor,actor+PC_AIRCRAFT_ANIMATION,elapsed,0);
        uint32_t frame=signed_half(actor+PC_AIRCRAFT_ANIM_FRAME);
        fc_frame_bounds(model,frame);
    }
    /* Animation can change the live actor. Sky Captain arrives with a
       strategy goal and skips both ordinary clocks. */
    if (fc_flight_class_roams(fc_get_u8(actor+PC_ACTOR_CLASS))) retarget(actor,elapsed);
    uint8_t movement=fc_get_u8(actor+PC_AIRCRAFT_MOVEMENT);
    uint32_t up[3]={0,65536,0};
    switch (movement) {
    case FC_AIRCRAFT_WAIT_RESET:
        if (fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_CAPTAIN) fc_set_u16(actor+PC_ACTOR_HEALTH,65535);
        return;
    case FC_AIRCRAFT_FALLING:
        if (!fall(actor,elapsed,up)) return;
        break;
    case FC_AIRCRAFT_RISING:
        rise(actor,elapsed);
        break;
    default: {
        uint32_t target[3],command[3];
        choose_destination(actor,movement,target);
        uint32_t floor=steer_horizontal(actor,elapsed,target,command);
        command[1]=fc_flight_vertical(vertical_correction(actor,floor));
        update_direction(actor,command);
        travel(actor,elapsed,floor,up);
        break;
    }
    }
    publish_pose(actor,up);
}
