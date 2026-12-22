#ifndef FC_NATIVE_FLIGHT_H
#define FC_NATIVE_FLIGHT_H
#include <stdbool.h>
#include <stdint.h>
#include "gameplay/actors/actor_class.h"
#include "sky_captain_mode.h"
#include "math/native_vector.h"
typedef struct { uint32_t range,other,sign,half; } FcFlightRange;
FcFlightRange fc_flight_range(uint32_t dx,uint32_t dz);
uint32_t fc_flight_speed(uint32_t source);
uint32_t fc_flight_interval(uint32_t source);
uint32_t fc_flight_reciprocal(uint32_t span);

/* Sky Captain's movement state and strategy mode are independent. */
enum {
    FC_FLIGHT_NORMAL=0, FC_FLIGHT_RETURNING=1, FC_AIRCRAFT_MODE_2=2,
    FC_AIRCRAFT_FALLING=3, FC_AIRCRAFT_RISING=4, FC_AIRCRAFT_WAIT_RESET=5
};

/* Remap only at initialization. The first interval depends on a later
   read of the movement byte, including states outside the normal cycle. */
static inline uint8_t fc_flight_initial_movement(uint8_t authored) {
    return authored==FC_AIRCRAFT_MODE_2?FC_FLIGHT_RETURNING:authored;
}
static inline bool fc_flight_uses_pursuit_interval(uint8_t movement) {
    return movement==FC_FLIGHT_NORMAL;
}

enum {
    FC_FLIGHT_SPAWN_AT_GOAL=1, FC_FLIGHT_SPAWN_HIGH=2,
    FC_FLIGHT_SPAWN_GROUNDED=4, FC_FLIGHT_SPAWN_OVERRIDE_XZ=8,
    FC_FLIGHT_EXTRA_HEIGHT=0x20000
};
enum FcFlightAltitude { FC_FLIGHT_AT_HEIGHT, FC_FLIGHT_ABOVE_HEIGHT, FC_FLIGHT_ON_FLOOR };
enum FcFlightAltitude fc_flight_spawn_altitude(uint8_t options);

/* Falling skips even the class read. Sky Captain keeps the strategy
   goal. Both paths leave the random stream untouched. */
static inline bool fc_flight_home_checks_class(uint8_t movement) {
    return movement!=FC_AIRCRAFT_FALLING;
}
static inline bool fc_flight_class_roams(uint8_t kind) {
    return kind!=FC_CLASS_CAPTAIN;
}
uint32_t fc_flight_offset(uint32_t draw,uint32_t radius);

enum { FC_FLIGHT_HOME_RADIUS=0x4000 };
typedef enum {
    FC_FLIGHT_KEEP_GOAL, FC_FLIGHT_GO_HOME, FC_FLIGHT_SEEK_PICKUP, FC_FLIGHT_HEAL
} FcFlightRecovery;
typedef struct { FcFlightRecovery action; bool check_steering; } FcFlightApproach;
/* The threshold is a sign-extended halfword. Negative odd values
   round down in both modes that halve it. */
static inline uint32_t fc_flight_threshold(uint32_t threshold,uint8_t mode) {
    if (mode==FC_SKY_ESCORT || mode==FC_SKY_DEFEND)
        return fc_shift_signed(threshold,1);
    return threshold;
}
static inline bool fc_flight_at_home(uint32_t distance) {
    return (int32_t)distance<FC_FLIGHT_HOME_RADIUS;
}
FcFlightApproach fc_flight_approach(uint32_t home,bool found,uint32_t pickup);
uint32_t fc_flight_boost(uint32_t difficulty);

/* Only a new destination bypasses the countdown. Healing zeros the
   countdown before subtracting this tick, so strategy can run at once. */
static inline bool fc_flight_service_strategy(FcFlightRecovery action) {
    return action==FC_FLIGHT_KEEP_GOAL || action==FC_FLIGHT_HEAL;
}
static inline uint16_t fc_flight_countdown(uint16_t remaining,uint32_t elapsed) {
    return (uint16_t)(remaining-elapsed);
}
static inline bool fc_flight_due(uint16_t remaining) {
    return (remaining&0x8000)!=0;
}
enum { FC_FLIGHT_DIFFICULTY_STEP=80 };
typedef struct { uint32_t jitter,delay; } FcFlightReload;
uint32_t fc_flight_cooldown(uint32_t difficulty);
FcFlightReload fc_flight_reload(uint32_t base,uint8_t mode,uint32_t draw);
#endif
