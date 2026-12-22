/* Vehicle junction decisions. Positions in a graph are whole units,
   while a moving vehicle carries eight fractional bits between nodes. */
#ifndef FC_NATIVE_ROUTE_POLICY_H
#define FC_NATIVE_ROUTE_POLICY_H
#include "math/native_integer.h"
#include "native_navigation.h"

/* Closed is a node flag. All remaining flags belong to the vehicle. */
enum { FC_NODE_CLOSED=2, FC_NODE_UNUSED=1023, FC_ROUTE_EXITS=4 };
enum {
    FC_ROUTE_ALLOW_RETURN=1, FC_ROUTE_QUARTER_SPEED=2,
    FC_ROUTE_ASCEND=16, FC_ROUTE_ENABLE_BANK=32, FC_ROUTE_STOP=64,
    FC_ROUTE_VERTICAL=FC_ROUTE_ASCEND|FC_ROUTE_STOP,
    FC_ROUTE_LOCK_PITCH=256, FC_ROUTE_REFRESH_POSE=512, FC_ROUTE_REVERSE=1024, FC_ROUTE_SNAP=2048,
    FC_ROUTE_LOCK_YAW=4096, FC_ROUTE_RETIRE_AT_END=32768, FC_ROUTE_TURN_SPEED=65536,
    FC_ROUTE_APPROACH=0x10000000, FC_ROUTE_DEPART=0x20000000,
    FC_ROUTE_TURN=FC_ROUTE_APPROACH|FC_ROUTE_DEPART
};

enum { FC_ROUTE_PENDING=-1, FC_ROUTE_NO_SUCCESSOR=-2 };
enum FcRouteScore {
    FC_ROUTE_UNUSED=-4, FC_ROUTE_BLOCKED=-3, FC_ROUTE_BACKTRACK=-2,
    FC_ROUTE_FALLBACK=-1, FC_ROUTE_EVALUATE=0
};

/* The mode occupies only four bits. Its upper group uses the same
   actor selectors. Both node modes bypass actor lookup. */
static inline unsigned fc_route_mode(uint32_t flags) {
    return (flags>>24)&15;
}
static inline uint32_t fc_route_set_mode(uint32_t flags,uint32_t mode) {
    return (flags&0xf0ffffffu)|(mode<<24);
}
enum { FC_ROUTE_NODE_SELECTOR=6, FC_ROUTE_LAST_MODE=14 };
static inline unsigned fc_route_selector(unsigned mode) {
    return mode>=9?mode-8:mode;
}

/* A match in history preempts the node's closed flag. When returns
   are allowed, even a second match must continue to the gate test. */
static inline enum FcRouteScore fc_route_revisit(unsigned age,uint8_t flags) {
    if (flags&FC_ROUTE_ALLOW_RETURN) return FC_ROUTE_EVALUATE;
    return age==0?FC_ROUTE_BACKTRACK:FC_ROUTE_FALLBACK;
}

/* These methods combine the two projection signs. fc_route_projection
   still uses the original mode when computing the signed dot product. */
enum FcRouteMethod { FC_ROUTE_DRAW, FC_ROUTE_TO_ACTOR, FC_ROUTE_TO_NODE, FC_ROUTE_DISABLED };
static inline enum FcRouteMethod fc_route_method(unsigned policy) {
    switch (policy) {
    case FC_ROUTE_RANDOM_SCORE: return FC_ROUTE_DRAW;
    case FC_ROUTE_TOWARD_ACTOR: case FC_ROUTE_AWAY_FROM_ACTOR: return FC_ROUTE_TO_ACTOR;
    case FC_ROUTE_TOWARD_NODE: case FC_ROUTE_TOWARD_NODE_14: return FC_ROUTE_TO_NODE;
    default: return FC_ROUTE_DISABLED;
    }
}

/* fc_bit_index gives the highest set bit of the projection's magnitude.
   Both zero and one give index zero. A negative projection scores below
   the midpoint even at that index. */
static inline uint32_t fc_route_direction_score(int negative,uint32_t bit_index) {
    return negative?31-bit_index:32+bit_index;
}

/* Read one offer at a time in reverse order. A tie consumes a fresh
   draw, including ties between fallbacks. Publish each change before
   looking at another exit, so the next draw observes the new leader. */
typedef struct { int32_t candidate, incumbent; } FcRouteOffer;
typedef struct {
    void *context;
    FcRouteOffer (*offer)(void *,unsigned exit);
    uint32_t (*draw)(void *);
    void (*select)(void *,unsigned exit);
} FcRouteBallot;
static inline void fc_route_rank(const FcRouteBallot *ballot) {
    for (unsigned k=FC_ROUTE_EXITS;k-->0;) {
        FcRouteOffer score=ballot->offer(ballot->context,k);
        if (score.candidate<FC_ROUTE_FALLBACK || score.candidate<score.incumbent) continue;
        if (score.candidate==score.incumbent && (ballot->draw(ballot->context)&1)) continue;
        ballot->select(ballot->context,k);
    }
}

/* Leave and enter are distinct operations even at the same node.
   Saturation suppresses the write and the second read of the tail. */
typedef struct { unsigned users; int write; } FcRouteTraffic;
static inline FcRouteTraffic fc_route_traffic(uint8_t tail,int entering) {
    unsigned users=tail&15;
    if (entering?users==15:users==0) return (FcRouteTraffic){users,0};
    return (FcRouteTraffic){entering?users+1:users-1,1};
}
static inline uint8_t fc_route_update_traffic(uint8_t tail,FcRouteTraffic traffic) {
    return (uint8_t)((tail&0xf0)|traffic.users);
}

/* The branch checks for an ordinary drive first. With either vertical
   bit and positive height it calls the vertical controller, including
   the parked case where both bits are set. */
enum FcRouteMotion { FC_ROUTE_DRIVE, FC_ROUTE_RISING, FC_ROUTE_DESCENDING, FC_ROUTE_PARKED };
static inline enum FcRouteMotion fc_route_motion(uint32_t flags) {
    switch (flags&FC_ROUTE_VERTICAL) {
    case 0: return FC_ROUTE_DRIVE;
    case FC_ROUTE_ASCEND: return FC_ROUTE_RISING;
    case FC_ROUTE_STOP: return FC_ROUTE_DESCENDING;
    default: return FC_ROUTE_PARKED;
    }
}

typedef struct { uint32_t distance; int crossed; } FcRouteProgress;
static inline FcRouteProgress fc_route_progress(uint32_t progress,int16_t length) {
    uint32_t distance=fc_asr32(progress,8);
    return (FcRouteProgress){distance,(int32_t)distance>=length};
}

/* A single speed setting spans both sides of the junction. The latch
   stays set even when the authored factor leaves the target unchanged. */
enum FcCornerAction { FC_CORNER_KEEP, FC_CORNER_ENTER, FC_CORNER_LEAVE };
static inline enum FcCornerAction fc_route_corner_action(uint32_t flags) {
    if (flags&FC_ROUTE_TURN_SPEED)
        return flags&FC_ROUTE_TURN?FC_CORNER_KEEP:FC_CORNER_LEAVE;
    return flags&FC_ROUTE_TURN?FC_CORNER_ENTER:FC_CORNER_KEEP;
}
#endif
