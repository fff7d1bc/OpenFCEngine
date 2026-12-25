/* Flight update for ordinary aircraft and Sky Captain. Start at
   fc_guest_flightstep. The resume entries continue an existing frame. */
#include "native_combat.h"
#include "native_cadence.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rewrite_combat_frame.h"

enum FlightPhase {
    FLIGHT_RISE,FLIGHT_PURSUE,FLIGHT_SCRATCH,FLIGHT_VECTOR,FLIGHT_SLOPE,FLIGHT_VERTICAL,
    FLIGHT_PITCH,FLIGHT_BASIS,FLIGHT_PUBLISH,FLIGHT_DONE,FLIGHT_FOLLOW,FLIGHT_HOME,
    FLIGHT_FALL,FLIGHT_TERMINAL
};

/* Both clocks expire strictly below zero, after a wrapping halfword
   store. The search draw sees the flags of the signed reread. */
static uint32_t battle_flight_countdown(uint32_t timer,uint32_t elapsed) {
    combat_store16(timer,fc_flight_countdown(combat_half(timer),elapsed));
    return combat_i16(timer);
}

static void battle_flight_search(uint32_t f,uint32_t remaining) {
    fc_frame_cmp16(remaining,0);
    combat_call(0x420763,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    MEM32(f-4)=0;
    MEM32(f-8)=0xffff0000u;
    combat_store16(g_esi+PC_AIRCRAFT_SEARCH_TIMER,fc_flight_search_delay(g_eax));
    g_eax=combat_i16(g_esi+PC_AIRCRAFT_SEARCH_RANGE);
    g_edx=combat_i16(g_esi+PC_AIRCRAFT_SEARCH_VALUE);
    g_ecx=combat_byte(g_esi+PC_AIRCRAFT_SEARCH_MODE);
    MEM32(f-12)=g_eax<<4;
    player_test(0);
    g_eax=combat_byte(g_esi+PC_AIRCRAFT_SEARCH_FIELD);
    MEM32(f-16)=g_ecx;
    MEM32(f-20)=g_edx;
    MEM32(f-24)=g_eax;
    MEM32(f-28)=g_esi;
    combat_call(0x4207a6,FC_ENTRY(fc_guest_selectactor),f-32,7);
    /* Publish the pointer first. A miss leaves the saved ID alone. */
    uint32_t selected=g_eax;
    combat_store(g_esi+PC_AIRCRAFT_TARGET,selected);
    if (selected) {
        g_ecx=combat_word(selected+PC_ACTOR_ID);
        combat_store(g_esi+PC_AIRCRAFT_TARGET_ID,g_ecx);
    }
}

/* A recycled slot still points to an actor. Check all 32 identity bits.
   Home selection sees the old pointer. Only then clear it, leaving the
   saved ID alone until the next successful search. */
static void battle_flight_check_target(uint32_t f,uint32_t aircraft) {
    uint32_t target=g_eax=combat_word(aircraft+PC_AIRCRAFT_TARGET);
    if (!target) return;
    uint32_t saved=g_edx=combat_word(aircraft+PC_AIRCRAFT_TARGET_ID);
    uint32_t current=g_ecx=combat_word(target+PC_ACTOR_ID);
    if (fc_cadence_same_generation(current,saved)) return;
    player_sub(saved,current);
    COMBAT_INVOKE(f,0x4207d9,FC_ENTRY(fc_guest_homepoint),aircraft);
    combat_store(g_esi+PC_AIRCRAFT_TARGET,0);
}

static void battle_flight_change_mode(uint32_t f) {
    uint8_t movement=combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT);
    g_eax=fc_frame_low8(g_eax,movement);
    fc_frame_test8(g_eax,g_eax);
    if (movement==FC_FLIGHT_NORMAL) {
        COMBAT_INVOKE(f,0x420815,FC_ENTRY(fc_guest_homepoint),g_esi);
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
        g_ebx=fc_frame_low16(g_ebx,combat_half(g_esi+PC_AIRCRAFT_HOME_INTERVAL));
        combat_call(0x42082b,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_ecx=(uint32_t)(int16_t)g_ebx;
    } else {
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
        g_ebx=fc_frame_low16(g_ebx,combat_half(g_esi+PC_AIRCRAFT_PURSUIT_INTERVAL));
        combat_call(0x42084b,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_edx=(uint32_t)(int16_t)g_ebx;
    }
    g_eax=fc_flight_delay(g_ebx,g_eax);
    combat_store16(g_esi+PC_AIRCRAFT_MOVEMENT_TIMER,g_eax);
}

/* Search and movement have separate clocks. Check even a fresh result,
   then read movement again. An expired pursuit can choose a second home
   goal in the same update as a lost target. */
static void battle_flight_retarget(uint32_t f) {
    uint32_t search=battle_flight_countdown(g_esi+PC_AIRCRAFT_SEARCH_TIMER,g_edi);
    if (fc_flight_due(search)) battle_flight_search(f,search);
    battle_flight_check_target(f,g_esi);

    uint8_t movement=combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT);
    g_eax=fc_frame_low8(g_eax,movement);
    if (!fc_flight_cycles(movement)) return;
    uint32_t remaining=battle_flight_countdown(g_esi+PC_AIRCRAFT_MOVEMENT_TIMER,g_edi);
    if (fc_flight_due(remaining)) battle_flight_change_mode(f);
}

static void battle_flight_rise(uint32_t f) {
    g_eax=fc_asr32(combat_word(g_esi+PC_AIRCRAFT_SPEED)*g_edi,9);
    g_ecx=g_esi+PC_ACTOR_X;
    g_edi=combat_word(g_esi+PC_ACTOR_Y);
    MEM32(f-4)=g_ecx;
    player_add(g_edi,g_eax);
    g_edi+=g_eax;
    combat_store(g_esi+PC_ACTOR_Y,g_edi);
    combat_call(0x420897,FC_ENTRY(fc_guest_flightheight),f-8,1);
    g_edx=combat_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
    g_ecx=combat_word(g_esi+PC_ACTOR_Y)-g_edx-g_eax;
    g_edx=combat_i16(g_esi+PC_AIRCRAFT_HEIGHT)<<4;
    if ((int32_t)g_ecx>(int32_t)g_edx)
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
    player_test(g_eax=0);
    MEM32(g_ebp-16)=65536;
    MEM32(g_ebp-12)=0;
    MEM32(g_ebp-20)=0;
}

static void battle_flight_destination(uint32_t origin) {
    MEM32(g_ebp-32)=combat_word(origin);
    MEM32(g_ebp-28)=g_ecx=combat_word(origin+4);
    MEM32(g_ebp-24)=g_eax=combat_word(origin+8);
}

static enum FlightPhase battle_flight_pursuit(uint32_t f) {
    g_ebx=fc_frame_low8(g_ebx,combat_byte(g_esi+PC_ACTOR_CLASS));
    if ((uint8_t)g_ebx==FC_CLASS_CAPTAIN) return FLIGHT_FOLLOW;
    g_eax=combat_word(g_esi+PC_ACTOR_X);
    g_edx=combat_word(g_esi+PC_AIRCRAFT_ORIGIN);
    g_ecx=combat_word(g_esi+PC_ACTOR_Z);
    FcFlightAxis x=fc_flight_axis(g_eax,g_edx);
    g_eax=x.distance;
    g_edx=combat_word(g_esi+PC_AIRCRAFT_ORIGIN+8);
    FcFlightAxis z=fc_flight_axis(g_ecx,g_edx);
    g_ecx=z.delta;
    g_edx=combat_i16(g_esi+PC_AIRCRAFT_LIMIT_X);
    player_sub(g_eax,g_edx);
    if (fc_flight_within(x,g_edx)) {
        g_ecx=z.distance;
        g_eax=combat_i16(g_esi+PC_AIRCRAFT_LIMIT_Z);
        player_sub(g_ecx,g_eax);
        if (fc_flight_within(z,g_eax)) return FLIGHT_FOLLOW;
    }
    /* Take the new goal and recheck the class after home selection.
       Preserve this destination in the frame across the return draw. */
    COMBAT_INVOKE(f,0x42092b,FC_ENTRY(fc_guest_homepoint),g_esi);
    g_edx=g_esi+PC_AIRCRAFT_GOAL;
    MEM32(g_ebp-32)=combat_word(g_edx);
    MEM32(g_ebp-28)=g_ecx=combat_word(g_edx+4);
    g_eax=combat_word(g_edx+8);
    g_edx=fc_frame_low8(g_edx,combat_byte(g_esi+PC_ACTOR_CLASS));
    MEM32(g_ebp-24)=g_eax;
    if ((uint8_t)g_edx==FC_CLASS_CAPTAIN) return FLIGHT_VECTOR;
    fc_frame_cmp8(g_edx,FC_CLASS_CAPTAIN);
    combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
    combat_call(0x42095b,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_eax=fc_flight_outside_delay(g_eax);
    combat_store16(g_esi+PC_AIRCRAFT_MOVEMENT_TIMER,g_eax);
    return FLIGHT_SCRATCH;
}

/* Only pursuit follows a target. A returning aircraft takes its stored
   goal even if a more recent search found a valid actor. */
static void battle_flight_follow(uint32_t aircraft,uint8_t kind) {
    uint32_t target=g_eax=combat_word(aircraft+PC_AIRCRAFT_TARGET);
    enum FcFlightGoal goal=fc_flight_goal(kind,target!=0);
    if (goal==FC_FLIGHT_TARGET) {
        battle_flight_destination(target+PC_ACTOR_X);
        return;
    }
    g_edx=aircraft+PC_AIRCRAFT_GOAL;
    battle_flight_destination(g_edx);
    if (goal==FC_FLIGHT_STORED_GOAL) return;
    combat_store8(aircraft+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
    g_edx=fc_frame_low16(g_edx,combat_half(aircraft+PC_AIRCRAFT_HOME_INTERVAL));
    uint16_t delay=fc_flight_orphan_delay(g_edx);
    g_edi=MEM32(g_ebp+16);
    combat_store16(aircraft+PC_AIRCRAFT_MOVEMENT_TIMER,delay);
}

static void battle_flight_vector(uint32_t f) {
    g_edx=MEM32(g_ebp-32);
    MEM32(f-4)=g_ebx=g_esi+PC_ACTOR_X;
    MEM32(g_ebp-20)=g_edx-combat_word(g_ebx);
    g_edx=combat_word(g_esi+PC_ACTOR_Y);
    MEM32(g_ebp-16)=g_ecx-g_edx;
    g_ecx=combat_word(g_esi+PC_ACTOR_Z);
    player_sub(g_eax,g_ecx);
    MEM32(g_ebp-12)=g_eax-g_ecx;
    MEM32(f-8)=g_eax=g_ebp-32;
    combat_call(0x420997,FC_ENTRY(fc_guest_ground_separation),f-12,2);
    g_edx=fc_frame_low8(g_edx,combat_byte(g_esi+PC_ACTOR_CLASS));
    if ((uint8_t)g_edx!=FC_CLASS_CAPTAIN) {
        g_ecx=fc_frame_low16(g_ecx,combat_half(g_esi+PC_AIRCRAFT_RETREAT_TIMER));
        if ((int16_t)g_ecx>0) combat_store16(g_esi+PC_AIRCRAFT_RETREAT_TIMER,g_ecx-g_edi);
    }
    g_ecx=combat_i16(g_esi+PC_AIRCRAFT_PROXIMITY);
    g_eax=fc_asr32(g_eax,4);
    int retreat=(int32_t)g_eax<(int32_t)g_ecx;
    if (!retreat) {
        uint32_t delay=combat_i16(g_esi+PC_AIRCRAFT_RETREAT_TIMER);
        fc_frame_cmp16(delay,0);
        retreat=(int32_t)delay>0;
    }
    if (retreat) {
        MEM32(g_ebp-20)=0u-MEM32(g_ebp-20);
        MEM32(g_ebp-16)=g_ecx=0u-MEM32(g_ebp-16);
        MEM32(g_ebp-12)=g_eax=0u-MEM32(g_ebp-12);
        fc_frame_cmp8(g_edx,FC_CLASS_CAPTAIN);
        if ((uint8_t)g_edx!=FC_CLASS_CAPTAIN) {
            uint32_t delay=combat_i16(g_esi+PC_AIRCRAFT_RETREAT_TIMER);
            fc_frame_cmp16(delay,0);
            if ((int32_t)delay<=0) {
                combat_call(0x4209fb,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
                player_add(g_eax&127,150);
                g_eax=(g_eax&127)+150;
                combat_store16(g_esi+PC_AIRCRAFT_RETREAT_TIMER,g_eax);
            }
        }
    }
    g_ecx=g_ebp-20;
    MEM32(g_ebp-16)=0;
    COMBAT_INVOKE(f,0x420a1a,FC_ENTRY(fc_guest_capvector),g_ecx);
    g_edi=battle_shift_right(combat_i16(g_esi+PC_AIRCRAFT_STEERING)*MEM32(g_ebp+16),3);
    COMBAT_INVOKE(f,0x420a31,FC_ENTRY(fc_guest_flightheight),g_ebx);
    g_edx=combat_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
    g_ebx=g_eax;
    g_eax=g_ebp-20;
    player_add(g_ebx,g_edx);
    g_ebx+=g_edx;
    COMBAT_INVOKE(f,0x420a49,FC_ENTRY(fc_guest_scale_xyz),g_edi,g_eax);
}

/* The terrain sample plus model clearance is still in EBX. Preserve the
   opposite scratch order on the two slopes and skip the unused scale. */
static enum FlightPhase battle_flight_height(void) {
    int16_t height=(int16_t)combat_half(g_esi+PC_AIRCRAFT_HEIGHT);
    g_ecx=combat_word(g_esi+PC_ACTOR_Y);
    FcFlightBand band=fc_flight_band(g_ebx,height,g_ecx);
    uint32_t limit=band.lower?PC_AIRCRAFT_LOWER:PC_AIRCRAFT_UPPER;
    FcFlightCorrection lift=fc_flight_correction(band,(int16_t)combat_half(g_esi+limit));
    g_edx=lift.edge;
    if (lift.fixed_lift) {
        g_eax=(uint32_t)lift.fixed_lift;
        return FLIGHT_VERTICAL;
    }
    if (band.lower) {
        MEM32(g_ebp-4)=combat_word(g_esi+PC_AIRCRAFT_LOWER_SCALE);
        MEM32(g_ebp-8)=lift.error;
    } else {
        MEM32(g_ebp-8)=combat_word(g_esi+PC_AIRCRAFT_UPPER_SCALE);
        MEM32(g_ebp-4)=lift.error;
    }
    g_eax=fc_fixed_product(MEM32(g_ebp-4),MEM32(g_ebp-8));
    return FLIGHT_SLOPE;
}

static void battle_flight_steer(uint32_t f) {
    g_ecx=fc_flight_vertical(g_eax);
    fc_frame_test32(g_ecx?UINT32_MAX:0,g_eax);
    g_edx=g_ebp-20;
    g_eax=g_esi+PC_AIRCRAFT_BANK;
    MEM32(f-4)=g_eax;
    MEM32(f-8)=g_edx;
    MEM32(g_ebp-16)=g_ecx;
    combat_call(0x420aff,FC_ENTRY(fc_guest_smooth_vector_history),f-12,2);
    g_ecx=combat_word(g_esi+PC_AIRCRAFT_BANK+4);
    MEM32(f-4)=g_edi=g_esi+PC_AIRCRAFT_DIRECTION;
    g_edx=MEM32(g_ebp-16);
    g_ecx=fc_flight_bank_y(g_ecx);
    g_eax=MEM32(g_ebp-20);
    combat_store(g_esi+PC_AIRCRAFT_BANK+4,g_ecx);
    g_ecx=combat_word(g_edi)+g_eax;
    g_eax=MEM32(g_ebp-12);
    combat_store(g_edi,g_ecx);
    FcFlightTilt tilt=fc_flight_tilt(combat_word(g_esi+PC_AIRCRAFT_DIRECTION+4),g_edx);
    g_edx=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+8)+g_eax;
    combat_store(g_esi+PC_AIRCRAFT_DIRECTION+8,g_edx);
    g_edx=(tilt.combined>>31)*7;
    g_eax=tilt.loss;
    player_sub(tilt.combined,tilt.loss);
    g_ecx=tilt.damped;
    combat_store(g_esi+PC_AIRCRAFT_DIRECTION+4,g_ecx);
    combat_call(0x420b56,FC_ENTRY(fc_guest_capvector),f-8,1);
    uint32_t scaled_y=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+4);
    FcFlightPitch pitch=fc_flight_pitch((int32_t)scaled_y);
    player_sub(scaled_y,(uint32_t)pitch.compared);
    g_eax=(uint32_t)pitch.value;
}

/* Move on each normalized axis in order. The Z direction is read before
   publishing Y, and the final height check can write Y a second time. */
static void battle_flight_travel(uint32_t advance,uint32_t floor) {
    MEM32(g_ebp-8)=g_eax=combat_word(g_edi);
    g_edx=combat_word(g_esi+PC_ACTOR_X)+fc_fixed_product(g_eax,advance);
    combat_store(g_esi+PC_ACTOR_X,g_edx);
    MEM32(g_ebp-8)=g_edx=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+4);
    g_edi=combat_word(g_esi+PC_ACTOR_Y)+fc_fixed_product(g_edx,advance);
    g_eax=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+8);
    combat_store(g_esi+PC_ACTOR_Y,g_edi);
    MEM32(g_ebp-8)=g_eax;
    g_edx=combat_word(g_esi+PC_ACTOR_Z)+fc_fixed_product(g_eax,advance);
    g_eax=combat_word(g_esi+PC_ACTOR_Y);
    combat_store(g_esi+PC_ACTOR_Z,g_edx);
    if ((int32_t)g_eax<(int32_t)floor) combat_store(g_esi+PC_ACTOR_Y,floor);
}

static void battle_flight_integrate(uint32_t f) {
    MEM32(f-4)=g_edi;
    combat_store(g_esi+PC_AIRCRAFT_DIRECTION+4,g_eax);
    combat_call(0x420b7f,FC_ENTRY(fc_guest_normalize),f-8,1);
    uint32_t previous_up_y=combat_word(g_esi+PC_AIRCRAFT_UP_Y);
    uint32_t speed=combat_word(g_esi+PC_AIRCRAFT_SPEED);
    g_ecx=MEM32(g_ebp+16);
    uint32_t advance=fc_flight_cruise(previous_up_y,speed,g_ecx);
    MEM32(g_ebp+16)=advance;
    battle_flight_travel(advance,g_ebx);
    /* Service the weapon after travel, before the next pose is published. */
    if (combat_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN ||
        combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT)==FC_FLIGHT_NORMAL) {
        g_edx=combat_word(g_esi+PC_AIRCRAFT_CADENCE+PC_CADENCE_CONFIG);
        g_eax=g_esi+PC_AIRCRAFT_CADENCE;
        if (g_edx) {
            player_test(g_edx);
            COMBAT_INVOKE(f,0x420c59,FC_ENTRY(fc_guest_cadenceupdate),g_eax,g_ecx,g_esi,0,1);
        }
    }
    g_eax=combat_word(g_esi+PC_AIRCRAFT_BANK+4);
    g_ecx=combat_word(g_esi+PC_AIRCRAFT_BANK);
    g_edx=combat_word(g_esi+PC_AIRCRAFT_BANK+8);
    player_add(g_eax,0x2000);
    MEM32(g_ebp-20)=g_ecx;
    MEM32(g_ebp-12)=g_edx;
    MEM32(g_ebp-16)=g_eax+=0x2000;
}

static void battle_flight_publish(uint32_t f) {
    combat_call(0x420c8d,FC_ENTRY(fc_guest_forward_up),f-16,3);
    g_ecx=MEM32(g_ebp+12);
    g_eax=combat_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_edx=combat_word(g_ecx);
    g_eax=battle_shift_left(g_eax,PC_BOX_POSE_SHIFT);
    g_ecx=combat_word(g_edx+PC_MODEL_CONTACT_BOXES);
    MEM32(f-8)=g_edx=g_eax+g_ecx+PC_BOX_FIRST;
    MEM32(f-12)=g_edi;
    combat_call(0x420cae,FC_ENTRY(fc_guest_model_point),f-16,3);
}

static void battle_flight_landing(uint32_t f) {
    g_ecx=combat_word(PC_SESSION);
    uint16_t level=combat_half(g_ecx+PC_SESSION_LEVEL);
    g_eax=fc_frame_low16(g_eax,fc_flight_landing_periods(level));
    g_ecx=fc_frame_low16(g_ecx,combat_half(g_esi+PC_ACTOR_MAX_HEALTH));
    combat_store16(g_esi+PC_ACTOR_HEALTH,g_ecx);
    g_ecx=fc_frame_low8(g_ecx,combat_byte(g_esi+PC_ACTOR_BANDS));
    combat_store16(g_esi+PC_AIRCRAFT_RESET_TIMER,fc_flight_landing_delay(level));
    g_edx=combat_word(g_esi+PC_ACTOR_FLAGS)|0x35;
    combat_store(g_esi+PC_ACTOR_FLAGS,g_edx);
    g_eax=g_edx;
    if ((uint8_t)g_ecx && !(g_eax&0x40000)) {
        fc_frame_test32(g_eax,0x40000);
        COMBAT_INVOKE(f,0x420dce,FC_ENTRY(fc_guest_healthrefresh),g_esi,0);
    }
    g_edx=fc_frame_low8(g_edx,(combat_byte(g_esi+PC_ACTOR_DAMAGE_KIND)>>3)&30);
    g_ecx=fc_frame_low8(g_ecx,combat_byte(g_esi+PC_ACTOR_BANDS));
    fc_frame_test16(0,0);
    g_eax=fc_frame_low16(g_eax,(uint8_t)g_edx);
    MEM32(f-4)=2;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=0;
    MEM32(f-16)=g_esi;
    MEM32(f-20)=g_ecx;
    combat_store16(g_esi+PC_ACTOR_HEALTH,65535);
    combat_call(0x420df4,FC_ENTRY(fc_guest_impactrequest),f-24,5);
    g_eax=combat_word(g_esi+PC_ACTOR_CAPTAIN_STATE);
    g_ecx=combat_word(g_eax+0x48);
    if (!g_ecx) {
        g_edx=combat_word(PC_MISSION_CLOCK);
        combat_store(g_eax+0x48,g_edx);
    }
    g_eax=combat_word(g_esi+PC_ACTOR_CAPTAIN_STATE);
    combat_store16(g_eax+0x3e,combat_half(g_eax+0x3e)+1);
    g_eax=combat_word(g_esi+PC_ACTOR_KILLER);
    if (g_eax) {
        fc_frame_test32(g_eax,0x3fffffff);
        g_eax&=0x3fffffff;
        COMBAT_INVOKE(f,0x420e2c,FC_ENTRY(fc_guest_find_actor_by_id),g_eax);
        if (g_eax) {
            g_ecx=combat_word(PC_PLAYER_ACTORS);
            if (g_ecx) {
                g_eax=combat_half(g_eax+PC_ACTOR_NUMBER)&0x3fff;
                if (g_eax==combat_half(g_ecx+PC_ACTOR_NUMBER)) {
                    g_eax=combat_word(g_ecx+PC_ACTOR_PLAYER);
                    combat_store16(g_eax+0x14,combat_half(g_eax+0x14)+1);
                }
            }
        }
    }
    g_eax=combat_word(g_esi+0x98);
    if (g_eax) {
        player_test(g_eax);
        COMBAT_INVOKE(f,0x420e6b,FC_ENTRY(fc_guest_mission_expression),g_eax,0,UINT32_MAX,g_esi);
    }
}

static enum FlightPhase battle_flight_fall(uint32_t f) {
    g_eax=g_esi+PC_ACTOR_X;
    COMBAT_INVOKE(f,0x420d66,FC_ENTRY(fc_guest_floorquery),g_eax,0,0,0);
    g_edx=fc_asr32(combat_word(g_esi+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS),1)+g_eax;
    g_eax=combat_word(g_esi+PC_ACTOR_Y);
    player_sub(g_eax,g_edx);
    if ((int32_t)g_eax<=(int32_t)g_edx) {
        if (combat_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN) battle_flight_landing(f);
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_WAIT_RESET);
        return FLIGHT_DONE;
    }
    g_ebx=g_esi+PC_AIRCRAFT_BANK;
    g_edi=g_esi+PC_AIRCRAFT_GOAL;
    COMBAT_INVOKE(f,0x420e97,FC_ENTRY(fc_guest_advance_coarse),g_ebx,g_edi,0xfffffc00u,g_ebx);
    combat_call(0x420e9f,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_edx=combat_word(g_esi+PC_AIRCRAFT_BANK+4);
    g_ecx=(3u-(g_eax&15))<<9;
    MEM32(f-4)=g_edi;
    MEM32(f-8)=g_eax=MEM32(g_ebp+16)<<8;
    player_add(g_edx,g_ecx);
    g_edx+=g_ecx;
    MEM32(f-12)=g_ebx;
    MEM32(f-16)=g_edi;
    combat_store(g_esi+PC_AIRCRAFT_BANK+4,g_edx);
    MEM32(g_ebp+16)=g_eax;
    combat_call(0x420ecc,FC_ENTRY(fc_guest_advance_coarse),f-20,4);
    g_edx=MEM32(g_ebp+16);
    g_eax=g_esi+PC_ACTOR_X;
    COMBAT_INVOKE(f,0x420ede,FC_ENTRY(fc_guest_advance_coarse),g_eax,g_edi,g_edx,g_eax);
    g_ebx=g_esi+PC_AIRCRAFT_DIRECTION;
    g_edx=combat_word(g_esi+PC_ACTOR_BASIS+12);
    MEM32(f-4)=g_ebx;
    MEM32(g_ebp-20)=g_edx;
    g_edx=g_ebx;
    g_eax=combat_word(g_esi+PC_AIRCRAFT_UP_Y);
    player_add(g_eax,0x2000);
    g_ecx=combat_word(g_esi+PC_ACTOR_BASIS+20);
    MEM32(g_ebp-16)=g_eax+0x2000;
    g_eax=combat_word(g_edi);
    MEM32(g_ebp-12)=g_ecx;
    g_ecx=combat_word(g_edi+4);
    combat_store(g_edx,g_eax);
    g_eax=combat_word(g_edi+8);
    combat_store(g_edx+4,g_ecx);
    combat_store(g_edx+8,g_eax);
    combat_call(0x420f17,FC_ENTRY(fc_guest_normalize),f-8,1);
    MEM32(f-4)=g_edi=g_esi+PC_ACTOR_BASIS;
    MEM32(f-8)=g_ecx=g_ebp-20;
    MEM32(f-12)=g_ebx;
    return FLIGHT_PUBLISH;
}

static void battle_flight(uint32_t f,enum FlightPhase phase) {
    if (phase==FLIGHT_TERMINAL) {
        /* In state five only the captain waits for a reset command. */
        if (combat_byte(g_esi+PC_ACTOR_CLASS)!=FC_CLASS_CAPTAIN)
            combat_store16(g_esi+PC_ACTOR_HEALTH,65535);
        phase=FLIGHT_DONE;
    }
    if (phase==FLIGHT_FALL) phase=battle_flight_fall(f);
    if (phase==FLIGHT_RISE) {
        battle_flight_rise(f);
        phase=FLIGHT_BASIS;
    }
    if (phase==FLIGHT_PURSUE) phase=battle_flight_pursuit(f);
    if (phase==FLIGHT_FOLLOW || phase==FLIGHT_HOME) {
        if (phase==FLIGHT_FOLLOW) battle_flight_follow(g_esi,(uint8_t)g_ebx);
        else battle_flight_destination(g_esi+PC_AIRCRAFT_GOAL);
        phase=FLIGHT_VECTOR;
    }
    if (phase==FLIGHT_SCRATCH) {
        /* State two uses the destination already present in the frame. */
        g_eax=MEM32(g_ebp-24);
        g_ecx=MEM32(g_ebp-28);
        phase=FLIGHT_VECTOR;
    }
    if (phase==FLIGHT_VECTOR) {
        battle_flight_vector(f);
        phase=battle_flight_height();
    }
    if (phase==FLIGHT_SLOPE) {
        g_eax=fc_flight_slope(g_eax);
        phase=FLIGHT_VERTICAL;
    }
    if (phase==FLIGHT_VERTICAL) {
        battle_flight_steer(f);
        phase=FLIGHT_PITCH;
    }
    if (phase==FLIGHT_PITCH) {
        battle_flight_integrate(f);
        phase=FLIGHT_BASIS;
    }
    if (phase==FLIGHT_BASIS) {
        MEM32(f-4)=g_edi=g_esi+PC_ACTOR_BASIS;
        MEM32(f-8)=g_eax=g_ebp-20;
        MEM32(f-12)=g_ecx=g_esi+PC_AIRCRAFT_DIRECTION;
        phase=FLIGHT_PUBLISH;
    }
    if (phase==FLIGHT_PUBLISH) battle_flight_publish(f);
    player_test(g_eax=0);
    battle_return_frame(f);
}

void fc_guest_flightstep(void) {
    uint32_t f=g_esp-48;
    battle_save_frame(g_esp,32);
    g_esi=MEM32(g_ebp+12);
    g_eax=combat_word(g_esi+PC_ACTOR_MODEL);
    MEM32(g_ebp+12)=g_ebx=g_esi+PC_ACTOR_MODEL;
    g_ecx=combat_word(g_eax+PC_MODEL_CLIPS);
    g_edi=MEM32(g_ebp+16);
    if (g_ecx) {
        player_test(g_ecx);
        g_ecx=g_esi+PC_AIRCRAFT_ANIMATION;
        COMBAT_INVOKE(f,0x42072a,FC_ENTRY(fc_guest_clip_step),g_esi,g_ecx,g_edi,0);
        g_edx=combat_i16(g_esi+PC_AIRCRAFT_ANIM_FRAME);
        COMBAT_INVOKE(f,0x42073b,FC_ENTRY(fc_guest_frame_bounds),g_ebx,g_edx);
    }
    /* Animation can change the live actor. Sky Captain arrives from
       flight_advance with a strategy goal and skips both ordinary clocks. */
    uint8_t kind=combat_byte(g_esi+PC_ACTOR_CLASS);
    if (fc_flight_class_roams(kind)) battle_flight_retarget(f);
    uint8_t movement=g_eax=combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT);
    player_sub(movement,FC_AIRCRAFT_WAIT_RESET);
    static const enum FlightPhase modes[]={
        [FC_FLIGHT_NORMAL]=FLIGHT_PURSUE, [FC_FLIGHT_RETURNING]=FLIGHT_HOME,
        [FC_AIRCRAFT_MODE_2]=FLIGHT_SCRATCH, [FC_AIRCRAFT_FALLING]=FLIGHT_FALL,
        [FC_AIRCRAFT_RISING]=FLIGHT_RISE, [FC_AIRCRAFT_WAIT_RESET]=FLIGHT_TERMINAL
    };
    if (movement<=FC_AIRCRAFT_WAIT_RESET) FC_SWITCH(0x420f48+4*movement);
    battle_flight(f,movement<=FC_AIRCRAFT_WAIT_RESET?modes[movement]:FLIGHT_SCRATCH);
}
void fc_guest_resume_flightstep_0(void) { battle_flight(g_esp,FLIGHT_RISE); }
void fc_guest_resume_flightstep_1(void) { battle_flight(g_esp,FLIGHT_PURSUE); }
void fc_guest_resume_flightstep_2(void) { battle_flight(g_esp,FLIGHT_SCRATCH); }
void fc_guest_resume_flightstep_3(void) { battle_flight(g_esp,FLIGHT_VECTOR); }
void fc_guest_resume_flightstep_4(void) { battle_flight(g_esp,FLIGHT_SLOPE); }
void fc_guest_resume_flightstep_5(void) { battle_flight(g_esp,FLIGHT_VERTICAL); }
void fc_guest_resume_flightstep_6(void) { battle_flight(g_esp,FLIGHT_PITCH); }
void fc_guest_resume_flightstep_7(void) { battle_flight(g_esp,FLIGHT_BASIS); }
void fc_guest_resume_flightstep_8(void) { battle_flight(g_esp+12,FLIGHT_PUBLISH); }
void fc_guest_resume_flightstep_9(void) { battle_flight(g_esp,FLIGHT_DONE); }
void fc_guest_resume_flightstep_10(void) { battle_flight(g_esp,FLIGHT_FOLLOW); }
void fc_guest_resume_flightstep_11(void) { battle_flight(g_esp,FLIGHT_HOME); }
void fc_guest_resume_flightstep_12(void) { battle_flight(g_esp,FLIGHT_FALL); }
void fc_guest_resume_flightstep_13(void) { battle_flight(g_esp,FLIGHT_TERMINAL); }
