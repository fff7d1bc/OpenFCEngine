/* Keep both random draws on their original sides of the world queries.
 * Three routines reuse their input words for intermediate results. */
#include "native_flight.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/actors/native_setupsvc.h"
#include "sky_captain_mode.h"
#include "math/native_vector.h"
#include "gameplay/actors/rewrite_actor_frame.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "rewrite_aircraft_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/weapons/rewrite_pickup_layout.h"

static void flight_scaled(uint32_t sp,int right) {
    actor_store(g_esi,g_eax);
    uint32_t z=actor_word(g_esi+8);
    unsigned count=g_ecx&31;
    if (count) {
        uint32_t bit=right?count-1:32-count;
        uint32_t carry=(z>>bit)&1;
        z=right?fc_shift_signed(z,count):z<<count;
        player_shift(z,carry);
    }
    actor_store(g_esi+4,g_edx);
    actor_store(g_esi+8,z);
    g_eax=g_edi;
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_resume_capvector_0(void) { flight_scaled(g_esp+8,0); }

void fc_guest_capvector(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_esi=MEM32(sp+4);
    actor_call(0x457f67,FC_ENTRY(fc_guest_distance3),sp-16,1);
    MEM32(sp-12)=g_edi=g_eax;
    actor_call(0x457f72,FC_ENTRY(fc_guest_exponent),sp-16,1);
    int right=(int32_t)g_eax>15;
    if (right) {
        player_sub(g_eax,15);
        g_ecx=g_eax-15;
        g_eax=fc_shift_signed(actor_word(g_esi),g_ecx&31);
        g_edx=fc_shift_signed(actor_word(g_esi+4),g_ecx&31);
    } else {
        player_sub(15,g_eax);
        g_ecx=15-g_eax;
        g_edx=actor_word(g_esi+4)<<(g_ecx&31);
        g_eax=actor_word(g_esi)<<(g_ecx&31);
    }
    flight_scaled(sp,right);
}

/* Match the complete live ID. A caller resolving a tagged source decides
 * which bits to strip before it asks for the actor. */
void fc_guest_find_actor_by_id(void) {
    g_eax=actor_word(PC_ACTOR_HEAD);
    if (g_eax) g_ecx=MEM32(g_esp+4);
    while (g_eax) {
        uint32_t id=actor_word(g_eax+PC_ACTOR_ID);
        if (id==g_ecx) {
            player_sub(id,g_ecx);
            break;
        }
        g_eax=actor_word(g_eax+PC_ACTOR_NEXT);
    }
    if (!g_eax) player_test(0);
    g_esp+=4;
}

/* Keep the first health pickup on a distance tie. The winning distance
   replaces the reference argument, leaving the actor pointer live here. */
void fc_guest_recoverycheck(void) {
    uint32_t sp=g_esp;
    actor_save(sp-4);
    uint32_t reference=MEM32(sp+4);
    MEM32(sp-4)=0;
    for (uint32_t p=actor_word(PC_ACTOR_HEAD);p;p=actor_word(p+PC_ACTOR_NEXT)) {
        if (!actor_word(p+PC_ACTOR_ID) || actor_byte(p+PC_ACTOR_CLASS)!=16 ||
            !(actor_word(p+PC_PICKUP_PAYLOAD)&FC_PICKUP_HEALTH))
            continue;
        uint32_t x=actor_word(reference+PC_ACTOR_X);
        uint32_t px=actor_word(p+PC_ACTOR_X);
        uint32_t pz=actor_word(p+PC_ACTOR_Z);
        uint32_t z=actor_word(reference+PC_ACTOR_Z);
        uint32_t score=fc_flight_range(x-px,z-pz).range;
        if (!MEM32(sp-4) || (int32_t)score<(int32_t)MEM32(sp+4)) {
            MEM32(sp-4)=p;
            MEM32(sp+4)=score;
        }
    }
    g_ecx=g_eax=MEM32(sp-4);
    player_test(g_eax);
    if (g_eax) actor_store(MEM32(sp+8),g_edx=MEM32(sp+4));
    actor_return(sp-4);
    g_esp=sp+4;
}

/* Each axis draws before reading its signed radius and origin. */
static void flight_home_axis(uint32_t sp,uint32_t site,uint32_t limit,uint32_t axis) {
    actor_call(site,FC_ENTRY(fc_guest_rng_draw_primary),sp-8,0);
    g_ecx=actor_i16(g_esi+limit);
    g_edx=actor_word(g_esi+PC_AIRCRAFT_ORIGIN+axis);
    g_eax=fc_flight_offset(g_eax,g_ecx);
    player_add(g_edx,g_eax);
    g_edx+=g_eax;
    actor_store(g_esi+PC_AIRCRAFT_GOAL+axis,g_edx);
}

void fc_guest_homepoint(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    uint32_t movement=actor_byte(g_esi+PC_AIRCRAFT_MOVEMENT);
    fc_frame_cmp8(movement,FC_AIRCRAFT_FALLING);
    if (fc_flight_home_checks_class(movement)) {
        uint32_t kind=actor_byte(g_esi+PC_ACTOR_CLASS);
        fc_frame_cmp8(kind,FC_CLASS_CAPTAIN);
        if (fc_flight_class_roams(kind)) {
            actor_store(g_esi+PC_AIRCRAFT_GOAL+4,g_eax=actor_word(g_esi+PC_AIRCRAFT_ORIGIN+4));
            flight_home_axis(sp,0x4206a0,PC_AIRCRAFT_LIMIT_X,0);
            flight_home_axis(sp,0x4206ca,PC_AIRCRAFT_LIMIT_Z,8);
        }
    }
    fc_frame_return_esi(sp);
}

static void flight_initial_movement(uint32_t node,uint32_t source) {
    uint8_t authored=actor_byte(source+PC_AIRCRAFT_DEF_MOVEMENT);
    actor_store8(node+PC_AIRCRAFT_MOVEMENT,authored);
    uint8_t movement=fc_flight_initial_movement(authored);
    if (movement!=authored) actor_store8(node+PC_AIRCRAFT_MOVEMENT,movement);
    actor_store8(node+PC_AIRCRAFT_OPTIONS,actor_byte(source+PC_AIRCRAFT_DEF_OPTIONS));

    /* Only the pursuit branch reloads a stored halfword. The home
       branch keeps the result of the second conversion. */
    uint32_t pursuit=fc_flight_interval(actor_i16(source+PC_AIRCRAFT_DEF_PURSUIT_INTERVAL));
    actor_store16(node+PC_AIRCRAFT_PURSUIT_INTERVAL,pursuit);
    uint32_t home=fc_flight_interval(actor_i16(source+PC_AIRCRAFT_DEF_HOME_INTERVAL));
    actor_store16(node+PC_AIRCRAFT_HOME_INTERVAL,home);
    uint32_t initial=home;
    if (fc_flight_uses_pursuit_interval(actor_byte(node+PC_AIRCRAFT_MOVEMENT)))
        initial=actor_half(node+PC_AIRCRAFT_PURSUIT_INTERVAL);
    actor_store16(node+PC_AIRCRAFT_MOVEMENT_TIMER,initial);
    actor_store16(node+PC_AIRCRAFT_SEARCH_TIMER,UINT16_MAX);
    actor_store16(node+PC_AIRCRAFT_RETREAT_TIMER,UINT16_MAX);
}

static void flight_properties(uint32_t node,uint32_t source) {
    actor_store(node+PC_AIRCRAFT_TARGET,0);
    actor_store8(node+PC_AIRCRAFT_SEARCH_MODE,actor_byte(source+PC_AIRCRAFT_DEF_SEARCH_MODE));
    actor_store8(node+PC_AIRCRAFT_SEARCH_FIELD,actor_byte(source+PC_AIRCRAFT_DEF_SEARCH_FIELD));
    actor_store16(node+PC_AIRCRAFT_SEARCH_VALUE,actor_half(source+PC_AIRCRAFT_DEF_SEARCH_VALUE));
    actor_store16(node+PC_AIRCRAFT_PROXIMITY,actor_half(source+PC_AIRCRAFT_DEF_PROXIMITY));
    actor_store16(node+PC_AIRCRAFT_SEARCH_RANGE,actor_half(source+PC_AIRCRAFT_DEF_SEARCH_RANGE));
    uint32_t limit_z=actor_i16(source+PC_AIRCRAFT_DEF_LIMIT_Z);
    actor_store16(node+PC_AIRCRAFT_LIMIT_Z,fc_shift_signed(limit_z,5));
    uint32_t limit_x=actor_i16(source+PC_AIRCRAFT_DEF_LIMIT_X);
    actor_store16(node+PC_AIRCRAFT_LIMIT_X,fc_shift_signed(limit_x,5));
    actor_store16(node+PC_AIRCRAFT_LOWER,actor_half(source+PC_AIRCRAFT_DEF_LOWER));
    actor_store16(node+PC_AIRCRAFT_HEIGHT,actor_half(source+PC_AIRCRAFT_DEF_HEIGHT));
    actor_store16(node+PC_AIRCRAFT_UPPER,actor_half(source+PC_AIRCRAFT_DEF_UPPER));
    actor_store16(node+PC_AIRCRAFT_STEERING,actor_half(source+PC_AIRCRAFT_DEF_STEERING));
    uint32_t raw=actor_i16(source+PC_AIRCRAFT_DEF_SPEED);
    g_ecx=raw<<12;
    uint32_t speed=fc_flight_speed(raw);
    g_eax=actor_byte(node+PC_AIRCRAFT_OPTIONS);
    actor_store(node+PC_AIRCRAFT_SPEED,speed);
    g_edx=fc_shift_signed(speed,8);
    fc_frame_test8(g_eax,FC_FLIGHT_SPAWN_OVERRIDE_XZ);
    actor_store(node+PC_AIRCRAFT_NOMINAL_SPEED,g_edx);
    if (g_eax&FC_FLIGHT_SPAWN_OVERRIDE_XZ) {
        actor_store(node+PC_ACTOR_Z,g_ecx=actor_i16(source+PC_AIRCRAFT_DEF_SPAWN_Z)<<9);
        uint32_t x=actor_i16(source+PC_AIRCRAFT_DEF_SPAWN_X);
        g_edx=x<<9;
        player_shift(g_edx,(x>>23)&1);
        actor_store(node+PC_ACTOR_X,g_edx);
    }
}

/* Keep the floor in EAX and nominal altitude in ECX for the final
   adjustment. Repositioning samples both again at the new location. */
static void flight_support(uint32_t sp,uint32_t site) {
    MEM32(sp-20)=MEM32(sp-24)=MEM32(sp-28)=0;
    MEM32(sp-32)=g_edi;
    actor_call(site,FC_ENTRY(fc_guest_floorquery),sp-36,4);
    g_ecx=actor_i16(g_esi+PC_AIRCRAFT_HEIGHT)<<4;
    player_add(g_ecx,g_eax);
    g_ecx+=g_eax;
    actor_store(g_esi+PC_ACTOR_Y,g_ecx);
}

static void flight_spawn(uint32_t sp) {
    g_edi=g_esi+PC_ACTOR_X;
    flight_support(sp,0x42050b);
    g_edx=g_esi+PC_AIRCRAFT_ORIGIN;
    actor_store(g_edx,actor_word(g_edi));
    actor_store(g_edx+4,g_ebp=actor_word(g_edi+4));
    actor_store(g_edx+8,g_ebx=actor_word(g_edi+8));
    g_edx=actor_al(g_edx,actor_byte(g_esi+PC_AIRCRAFT_OPTIONS));
    if (g_edx&FC_FLIGHT_SPAWN_AT_GOAL) {
        fc_frame_test8(g_edx,FC_FLIGHT_SPAWN_AT_GOAL);
        MEM32(sp-20)=g_esi;
        actor_call(0x420546,FC_ENTRY(fc_guest_homepoint),sp-24,1);
        g_ecx=g_edi;
        player_test(g_ebx=0);
        actor_store(g_edi,actor_word(g_esi+PC_AIRCRAFT_GOAL));
        actor_store(g_edi+4,g_edx=actor_word(g_esi+PC_AIRCRAFT_GOAL+4));
        actor_store(g_edi+8,g_eax=actor_word(g_esi+PC_AIRCRAFT_GOAL+8));
        flight_support(sp,0x42056c);
    } else g_ebx=0;

    g_edx=actor_al(g_edx,actor_byte(g_esi+PC_AIRCRAFT_OPTIONS));
    fc_frame_test8(g_edx,FC_FLIGHT_SPAWN_GROUNDED);
    switch (fc_flight_spawn_altitude((uint8_t)g_edx)) {
    case FC_FLIGHT_AT_HEIGHT:
        break;
    case FC_FLIGHT_ABOVE_HEIGHT:
        player_add(g_ecx,FC_FLIGHT_EXTRA_HEIGHT);
        actor_store(g_esi+PC_ACTOR_Y,g_ecx+FC_FLIGHT_EXTRA_HEIGHT);
        break;
    case FC_FLIGHT_ON_FLOOR:
        g_edx=actor_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
        player_add(g_edx,g_eax);
        g_edx+=g_eax;
        actor_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_RISING);
        actor_store(g_esi+PC_ACTOR_Y,g_edx);
        break;
    }
}

/* Draw the heading before choosing the next goal, even when the
   spawn position already came from an earlier home selection. */
static void flight_heading_and_goal(uint32_t sp) {
    MEM32(sp-20)=g_eax=sp+12;
    MEM32(sp-24)=g_ecx=sp+16;
    for (unsigned j=0;j<12;j+=4) actor_store(g_esi+PC_AIRCRAFT_BANK+j,0);
    actor_call(0x4205d1,FC_ENTRY(fc_guest_rng_draw_primary),sp-28,0);
    player_flags(FK_TEST,g_eax,4095,0);
    g_eax&=4095;
    MEM32(sp-28)=g_eax;
    actor_call(0x4205dc,FC_ENTRY(fc_guest_sincos),sp-32,3);
    g_ecx=MEM32(sp+12);
    actor_store(g_esi+PC_AIRCRAFT_DIRECTION+4,0);
    actor_store(g_esi+PC_AIRCRAFT_DIRECTION+8,g_ecx);
    actor_store(g_esi+PC_AIRCRAFT_DIRECTION,MEM32(sp+16));
    MEM32(sp-20)=g_edx=g_esi+PC_ACTOR_BASIS;
    MEM32(sp-24)=g_eax=g_esi+PC_AIRCRAFT_DIRECTION;
    actor_call(0x4205ff,FC_ENTRY(fc_guest_forward),sp-28,2);
    MEM32(sp-20)=g_esi;
    actor_call(0x420608,FC_ENTRY(fc_guest_homepoint),sp-24,1);
}

void fc_guest_flightinit(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    MEM32(sp-20)=g_eax=MEM32(sp+16);
    MEM32(sp-24)=g_edi=MEM32(sp+12);
    MEM32(sp-28)=g_esi=MEM32(sp+8);
    MEM32(sp-32)=g_ecx=MEM32(sp+4);
    actor_call(0x420398,FC_ENTRY(fc_guest_common_actor_method),sp-36,4);
    g_edi=actor_word(g_edi+8);
    MEM32(sp-20)=g_edx=g_esi+PC_AIRCRAFT_CADENCE;
    MEM32(sp-24)=g_eax=g_edi+PC_AIRCRAFT_DEF_AIM;
    actor_call(0x4203ae,FC_ENTRY(fc_guest_cadenceinit),sp-28,2);
    flight_initial_movement(g_esi,g_edi);
    flight_properties(g_esi,g_edi);
    flight_spawn(sp);
    flight_heading_and_goal(sp);
    uint32_t middle=actor_i16(g_esi+PC_AIRCRAFT_HEIGHT);
    uint32_t upper=actor_i16(g_esi+PC_AIRCRAFT_UPPER)-middle;
    uint32_t lower=middle-actor_i16(g_esi+PC_AIRCRAFT_LOWER);
    g_edi=fc_shift_signed(upper<<4,1);
    g_ecx=fc_shift_signed(lower<<4,1);
    actor_store(g_esi+PC_AIRCRAFT_UPPER_SCALE,fc_flight_reciprocal(upper));
    g_edx=g_ecx?0x80000000u%g_ecx:0;
    actor_store(g_esi+PC_AIRCRAFT_LOWER_SCALE,fc_flight_reciprocal(lower));
    g_eax=actor_word(actor_word(g_esi+PC_ACTOR_MODEL)+16);
    if (g_eax) {
        MEM32(sp-20)=0;
        player_add(g_esi,PC_AIRCRAFT_ANIMATION);
        g_esi+=PC_AIRCRAFT_ANIMATION;
        MEM32(sp-24)=1;
        MEM32(sp-28)=g_esi;
        MEM32(sp-32)=g_eax;
        actor_call(0x420668,FC_ENTRY(fc_guest_clip_initialize),sp-36,4);
    }
    player_test(g_eax=0);
    actor_return(sp);
}

static inline uint32_t captain_state(void) {
    return actor_word(g_esi+PC_ACTOR_CAPTAIN_STATE);
}

void fc_guest_recoveryreset(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    g_esi=MEM32(sp+4);
    g_eax=actor_lo(g_eax,actor_half(g_esi+PC_ACTOR_MAX_HEALTH));
    actor_store16(g_esi+PC_ACTOR_HEALTH,g_eax);
    actor_call(0x422bd0,FC_ENTRY(fc_guest_rng_draw_primary),sp-20,0);
    uint32_t health=actor_i16(g_esi+PC_ACTOR_MAX_HEALTH);
    uint32_t state=captain_state();
    actor_store16(state+PC_CAPTAIN_THRESHOLD,fc_shift_signed(health,1)-(g_eax&63));
    uint32_t status=actor_byte(g_esi+PC_ACTOR_DAMAGE_KIND);
    g_eax=captain_state();
    actor_store8(g_esi+PC_ACTOR_DAMAGE_KIND,status&15);
    g_ebx=0;
    actor_store(g_esi+PC_AIRCRAFT_SPEED,g_ecx=actor_word(g_eax+PC_CAPTAIN_SAVED_SPEED));
    actor_store16(g_esi+PC_AIRCRAFT_STEERING,actor_half(g_eax+PC_CAPTAIN_SAVED_STEERING));
    g_edx=actor_word(g_esi+PC_ACTOR_FLAGS);
    player_flags(FK_TEST,g_edx,0xfdffffca,0);
    actor_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_RISING);
    g_edx&=0xfdffffca;
    actor_store(g_esi+PC_ACTOR_FLAGS,g_edx);
    actor_store16(g_eax+PC_CAPTAIN_COUNTDOWN,0);
    MEM32(sp-20)=0;
    MEM32(sp-24)=g_esi;
    actor_call(0x422c29,FC_ENTRY(fc_guest_weapon_target),sp-28,2);
    g_eax=captain_state();
    MEM32(sp-20)=g_esi;
    actor_store8(g_eax+PC_CAPTAIN_MODE,FC_SKY_PATROL);
    actor_call(0x422c3b,FC_ENTRY(fc_guest_set_sky_captain_goal),sp-24,1);
    MEM32(sp-20)=g_ecx=sp-4;
    MEM32(sp-24)=g_edx=sp+4;
    actor_call(0x422c4d,FC_ENTRY(fc_guest_rng_draw_primary),sp-28,0);
    player_flags(FK_TEST,g_eax,4095,0);
    g_eax&=4095;
    MEM32(sp-28)=g_eax;
    actor_call(0x422c58,FC_ENTRY(fc_guest_sincos),sp-32,3);
    g_eax=g_esi+PC_AIRCRAFT_DIRECTION;
    actor_store(g_esi+PC_AIRCRAFT_DIRECTION+8,MEM32(sp-4));
    actor_store(g_eax,MEM32(sp+4));
    actor_store(g_esi+PC_AIRCRAFT_DIRECTION+4,0);
    actor_store(g_esi+PC_AIRCRAFT_BANK,0);
    g_edi=actor_word(g_esi+PC_AIRCRAFT_ORIGIN);
    actor_store(g_esi+PC_AIRCRAFT_BANK+4,0);
    actor_store(g_esi+PC_ACTOR_X,g_edi);
    actor_store(g_esi+PC_AIRCRAFT_BANK+8,0);
    actor_store(g_esi+PC_ACTOR_Y,g_edi=actor_word(g_esi+PC_AIRCRAFT_ORIGIN+4));
    actor_store(g_esi+PC_ACTOR_Z,g_ecx=actor_word(g_esi+PC_AIRCRAFT_ORIGIN+8));
    MEM32(sp-20)=g_edx=g_esi+PC_ACTOR_BASIS;
    MEM32(sp-24)=g_eax;
    actor_call(0x422ca6,FC_ENTRY(fc_guest_forward),sp-28,2);
    g_eax=captain_state();
    actor_store8(g_esi+PC_AIRCRAFT_MOVEMENT,actor_byte(g_eax+PC_CAPTAIN_SAVED_MOVEMENT));
    g_edx=actor_word(PC_SESSION);
    actor_store(g_edx+PC_SESSION_EVENT,9);
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_recoveryturn(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_ecx=actor_lo(g_ecx,actor_half(g_esi+PC_ACTOR_MAX_HEALTH));
    g_eax=actor_i16(g_esi+PC_ACTOR_HEALTH);
    actor_store16(g_esi+PC_ACTOR_HEALTH,g_ecx);
    g_ecx=actor_al(g_ecx,actor_byte(g_esi+PC_ACTOR_BANDS));
    player_flags(FK_NARROW(FK_TEST,24),g_ecx<<24,g_ecx<<24,0);
    if (g_ecx&255) {
        uint32_t state=actor_word(g_esi+PC_ACTOR_FLAGS);
        player_flags(FK_TEST,state,FC_ACTOR_SKIP_BANDS,0);
        if (!(state&FC_ACTOR_SKIP_BANDS)) {
            MEM32(sp-8)=g_eax;
            MEM32(sp-12)=g_esi;
            actor_call(0x420f83,FC_ENTRY(fc_guest_healthrefresh),sp-16,2);
        }
    }
    actor_call(0x420f8b,FC_ENTRY(fc_guest_rng_draw_primary),sp-8,0);
    g_edx=actor_lo(g_edx,fc_shift_signed(actor_i16(g_esi+PC_ACTOR_MAX_HEALTH),1));
    player_sub(g_edx,g_eax&63);
    g_edx-=g_eax&63;
    g_eax=captain_state();
    MEM32(sp-8)=g_esi;
    actor_store16(g_eax+PC_CAPTAIN_THRESHOLD,g_edx);
    actor_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
    actor_call(0x420fae,FC_ENTRY(fc_guest_set_sky_captain_goal),sp-12,1);
    actor_store16(captain_state()+PC_CAPTAIN_COUNTDOWN,0);
    g_eax=captain_state();
    actor_store(g_esi+PC_AIRCRAFT_SPEED,g_edx=actor_word(g_eax+PC_CAPTAIN_SAVED_SPEED));
    g_eax=actor_lo(g_eax,actor_half(g_eax+PC_CAPTAIN_SAVED_STEERING));
    actor_store16(g_esi+PC_AIRCRAFT_STEERING,g_eax);
    g_ecx=actor_word(PC_SESSION);
    g_esi=MEM32(sp-4);
    actor_store(g_ecx+PC_SESSION_EVENT,4);
    g_esp=sp+4;
}

/* All routes service both weapons before common flight. Each child
   can change the controller pointer used by the next service. */
static void flight_advance(uint32_t sp) {
    for (unsigned j=0;j<2;j++) {
        uint32_t state=captain_state();
        uint32_t offset=j?PC_CAPTAIN_SECOND_WEAPON:PC_CAPTAIN_FIRST_WEAPON;
        player_add(state,offset);
        if (j) g_edx=state+offset;
        else g_ecx=state+offset;
        MEM32(sp-20)=1;
        MEM32(sp-24)=0;
        MEM32(sp-28)=g_esi;
        MEM32(sp-32)=g_ebp;
        MEM32(sp-36)=state+offset;
        actor_call(j?0x4216c3:0x4216ab,FC_ENTRY(fc_guest_cadenceupdate),sp-40,5);
    }
    MEM32(sp-20)=g_ebp;
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_eax=MEM32(sp+4);
    actor_call(0x4216d2,FC_ENTRY(fc_guest_flightstep),sp-32,3);
    actor_return(sp);
}

static void reload_and_run_strategy(uint32_t sp) {
    g_eax=captain_state();
    MEM32(sp-20)=g_esi;
    actor_store16(g_eax+PC_CAPTAIN_COUNTDOWN,g_edi);
    actor_call(0x421693,FC_ENTRY(fc_guest_strategy),sp-24,1);
    flight_advance(sp);
}

/* Countdown arithmetic wraps to 16 bits. Zero still waits. A negative
   result triggers the decision even when subtracting a long update. */
static void advance_strategy_clock(uint32_t sp) {
    uint32_t timer=captain_state()+PC_CAPTAIN_COUNTDOWN;
    actor_store16(timer,fc_flight_countdown(actor_half(timer),g_ebp));
    g_eax=captain_state();
    if (!fc_flight_due(actor_half(g_eax+PC_CAPTAIN_COUNTDOWN))) {
        flight_advance(sp);
        return;
    }
    /* Expiry replaces the old countdown. Draw once, at the site for
       this strategy mode, even when the previous interval overran. */
    uint32_t difficulty=actor_word(actor_word(PC_SESSION)+PC_SESSION_LEVEL);
    uint32_t mode=actor_byte(g_eax+PC_CAPTAIN_MODE);
    g_ecx=actor_al(difficulty,mode);
    g_edx=difficulty*FC_FLIGHT_DIFFICULTY_STEP;
    g_edi=fc_flight_cooldown(difficulty);
    player_flags(FK_NARROW(FK_CMP,24),mode<<24,FC_SKY_DEFEND<<24,mode<FC_SKY_DEFEND);
    actor_call(mode==FC_SKY_DEFEND?0x42167e:0x421670,FC_ENTRY(fc_guest_rng_draw_primary),sp-20,0);
    FcFlightReload reload=fc_flight_reload(g_edi,mode,g_eax);
    if (mode==FC_SKY_DEFEND) player_sub(g_edi,reload.jitter);
    else player_add(g_edi,reload.jitter);
    g_edi=reload.delay;
    reload_and_run_strategy(sp);
}

/* The first turn toward home boosts speed and asks the fire controllers
   to restore their delay and team filter. This preserves the weapon
   target. Subsequent home goals only update coordinates. */
static void flight_begin_return(uint32_t sp) {
    actor_store(g_esi+PC_AIRCRAFT_GOAL,actor_word(g_ebx));
    actor_store(g_esi+PC_AIRCRAFT_GOAL+4,actor_word(g_ebx+4));
    uint32_t z=actor_word(g_ebx+8);
    actor_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
    actor_store(g_esi+PC_AIRCRAFT_GOAL+8,z);
    uint32_t world=actor_word(PC_SESSION);
    g_eax=actor_word(g_esi+PC_AIRCRAFT_SPEED);
    g_ecx=fc_flight_boost(actor_word(world+PC_SESSION_LEVEL));
    g_edx=fc_shift_signed(g_eax,g_ecx&31);
    player_add(g_edx,g_eax);
    g_edx+=g_eax;
    actor_store(g_esi+PC_AIRCRAFT_SPEED,g_edx);
    MEM32(sp-20)=0;
    MEM32(sp-24)=g_esi;
    actor_call(0x42172e,FC_ENTRY(fc_guest_weapon_target),sp-28,2);
}

static void flight_tighten_turn(void) {
    g_ecx=captain_state();
    uint32_t steering=actor_half(g_ecx+PC_CAPTAIN_SAVED_STEERING);
    if (g_eax) g_ecx=actor_lo(g_ecx,steering);
    if (actor_half(g_esi+PC_AIRCRAFT_STEERING)==steering) {
        if (g_eax) g_ecx<<=2;
        actor_store16(g_esi+PC_AIRCRAFT_STEERING,steering*4);
    }
}

static void flight_redirect(FcFlightRecovery action) {
    uint32_t source;
    if (action==FC_FLIGHT_SEEK_PICKUP) {
        source=g_eax+PC_ACTOR_X;
        g_edx=g_esi+PC_AIRCRAFT_GOAL;
    } else {
        source=captain_state()+PC_CAPTAIN_HOME;
        g_ecx=g_esi+PC_AIRCRAFT_GOAL;
    }
    actor_store(g_esi+PC_AIRCRAFT_GOAL,actor_word(source));
    uint32_t y=actor_word(source+4);
    if (action==FC_FLIGHT_SEEK_PICKUP) g_ecx=y;
    else g_edx=y;
    actor_store(g_esi+PC_AIRCRAFT_GOAL+4,y);
    actor_store(g_esi+PC_AIRCRAFT_GOAL+8,g_eax=actor_word(source+8));
}

static FcFlightRecovery flight_pickup(uint32_t sp) {
    /* The actor stays live in ESI. Its incoming argument becomes an out
       parameter and is overwritten only when a pickup was found. */
    MEM32(sp-20)=g_eax=sp+8;
    MEM32(sp-24)=g_esi;
    actor_call(0x421749,FC_ENTRY(fc_guest_recoverycheck),sp-28,2);
    uint32_t distance=0;
    if (g_eax) g_edx=distance=MEM32(sp+8);
    FcFlightApproach approach=fc_flight_approach(g_edi,g_eax!=0,distance);
    if (approach.check_steering) flight_tighten_turn();

    if (approach.action==FC_FLIGHT_HEAL) {
        uint32_t tags=actor_word(g_eax+PC_PICKUP_PAYLOAD);
        player_flags(FK_TEST,tags,FC_PICKUP_ONCE,0);
        if (tags&FC_PICKUP_ONCE) {
            MEM32(sp-20)=g_eax;
            actor_call(0x421793,FC_ENTRY(fc_guest_retireactor),sp-24,1);
        }
        MEM32(sp-20)=g_esi;
        actor_call(0x42179c,FC_ENTRY(fc_guest_recoveryturn),sp-24,1);
    } else if (approach.action!=FC_FLIGHT_KEEP_GOAL) {
        flight_redirect(approach.action);
    }
    return approach.action;
}

static FcFlightRecovery captain_recovery_goal(uint32_t sp) {
    g_ebx=g_edx+PC_CAPTAIN_HOME;
    uint32_t x=actor_word(g_esi+PC_ACTOR_X);
    uint32_t dx=x-actor_word(g_ebx);
    uint32_t z=actor_word(g_esi+PC_ACTOR_Z);
    FcFlightRange home=fc_flight_range(dx,z-actor_word(g_ebx+8));
    g_edi=home.range;
    g_ecx=home.other;
    g_eax=home.half;
    g_edx=home.sign;
    if (fc_flight_at_home(home.range)) {
        player_sub(g_edi,FC_FLIGHT_HOME_RADIUS);
        MEM32(sp-20)=g_esi;
        actor_call(0x421633,FC_ENTRY(fc_guest_recoveryturn),sp-24,1);
        return FC_FLIGHT_HEAL;
    }
    uint32_t movement=actor_byte(g_esi+PC_AIRCRAFT_MOVEMENT);
    g_eax=actor_al(g_eax,movement);
    if (movement==FC_FLIGHT_NORMAL) {
        flight_begin_return(sp);
        return FC_FLIGHT_GO_HOME;
    }
    if (movement==FC_FLIGHT_RETURNING) {
        player_flags(FK_NARROW(FK_CMP,24),1u<<24,1u<<24,0);
        return flight_pickup(sp);
    }
    return FC_FLIGHT_KEEP_GOAL;
}

/* This threshold concerns Sky Captain's own health. Patrol later checks
   the player's health in fc_sky_wounded. A new recovery destination skips
   the strategy clock for this update, while the weapons still advance. */
void fc_guest_recovery(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    g_esi=MEM32(sp+8);
    /* The opposing HUD sees the incoming health, even if a heal follows.
       The controller makes its decision from a fresh read. */
    uint32_t health=actor_i16(g_esi+PC_ACTOR_HEALTH);
    actor_store(captain_state()+PC_CAPTAIN_HUD_HEALTH,health);
    g_edx=captain_state();
    uint32_t mode=actor_byte(g_edx+PC_CAPTAIN_MODE);
    g_eax=fc_flight_threshold(actor_i16(g_edx+PC_CAPTAIN_THRESHOLD),mode);
    g_ecx=actor_i16(g_esi+PC_ACTOR_HEALTH);
    g_ebp=MEM32(sp+12);

    FcFlightRecovery action=FC_FLIGHT_KEEP_GOAL;
    if ((int32_t)g_ecx<(int32_t)g_eax) action=captain_recovery_goal(sp);
    if (fc_flight_service_strategy(action)) advance_strategy_clock(sp);
    else flight_advance(sp);
}

void fc_guest_resume_recovery_0(void) { advance_strategy_clock(g_esp+16); }
void fc_guest_resume_recovery_1(void) { reload_and_run_strategy(g_esp+16); }
void fc_guest_resume_recovery_2(void) { flight_advance(g_esp+16); }
