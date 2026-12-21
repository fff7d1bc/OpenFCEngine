#ifndef FC_NATIVE_AREASVC_H
#define FC_NATIVE_AREASVC_H
#include <stdint.h>

/* Ending stops reuse of a request. Only release frees its list slot. */
enum {
    FC_AREA_RELEASE=1, FC_AREA_ENDING=2, FC_POINT_STOP_AFTER_HIT=4,
    FC_AREA_SKIP_CONTACT=8, FC_AREA_RIBBON=0x57,
    FC_POINT_DURATION=50, FC_POINT_HIT_LIFE=10, FC_POINT_IMPACT_KIND=2,
    FC_POINT_AXIS_LIMIT=0x10000, FC_CHAIN_AXIS_LIMIT=0x14000,
    FC_CHAIN_WALL_DELAY=5, FC_CHAIN_TARGET_LIMIT=10
};

typedef struct { uint32_t remaining; int tick,expired; } FcAreaDeadline;
static inline int fc_area_timed(uint32_t remaining) {
    return (int32_t)remaining>=0;
}
FcAreaDeadline fc_area_deadline(uint32_t remaining,uint32_t elapsed);

typedef struct { uint8_t flags; int write; } FcPointHit;
FcPointHit fc_point_after_hit(uint8_t flags);
typedef struct { uint8_t remaining; int issue; } FcChainWall;
FcChainWall fc_chain_wall(uint8_t previous);

/* A full chain rejects even a new actor. Otherwise search by pointer
   in insertion order, stopping at the first match. */
enum FcChainTarget { FC_CHAIN_FULL, FC_CHAIN_REPEAT, FC_CHAIN_NEW };
typedef uint32_t (*FcChainTargetAt)(uint32_t chain,unsigned slot);
static inline enum FcChainTarget fc_chain_target(uint32_t chain,uint8_t count,
                                                  uint32_t actor,FcChainTargetAt at) {
    if (count>=FC_CHAIN_TARGET_LIMIT) return FC_CHAIN_FULL;
    for (unsigned i=0;i<count;++i)
        if (at(chain,i)==actor) return FC_CHAIN_REPEAT;
    return FC_CHAIN_NEW;
}

/* The tail is included. Only points strictly past the head can project
   onto the interior. Test the tail first, even on a zero-length segment. */
static inline int fc_chain_uses_tail(uint32_t tail_dot) {
    return (int32_t)tail_dot>=0;
}
static inline int fc_chain_past_head(uint32_t head_dot) {
    return (int32_t)head_dot>0;
}
static inline int fc_area_contact(uint32_t distance_squared,uint32_t radius_squared) {
    return (int32_t)distance_squared<(int32_t)radius_squared;
}
uint32_t fc_area_radius_squared(uint32_t radius);
int fc_point_in_range(uint32_t distance);
typedef struct { uint32_t value,carry; } FcAreaProjection;
FcAreaProjection fc_area_project(uint32_t dot,uint32_t scale);

uint32_t fc_area_velocity(uint32_t radius,uint32_t goal,uint32_t velocity,uint32_t elapsed);
uint32_t fc_area_dot_term(uint32_t a,uint32_t b);

/* Callers also retain the partial XY sum and the reduced
   Z component. All squares here have 12 fractional bits. */
typedef struct {
    uint32_t xy_squared, z;
    uint32_t distance_squared, reach_squared;
} FcPulseRange;
FcPulseRange fc_pulse_range(uint32_t dx,uint32_t dy,uint32_t dz,
                            uint32_t actor_radius,uint32_t diameter,uint32_t radius_squared);

#endif
