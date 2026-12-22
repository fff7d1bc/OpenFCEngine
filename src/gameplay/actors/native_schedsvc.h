#ifndef FC_NATIVE_SCHEDSVC_H
#define FC_NATIVE_SCHEDSVC_H
#include <stdint.h>
#include "gameplay/combat/native_health.h"

typedef struct {
    uint32_t level, half, pulse, tint, full;
} FcPalettePulse;

FcPalettePulse fc_actor_pulse(uint32_t clock);
uint32_t fc_actor_signal_channel(uint32_t prior, uint8_t damage_kind);

/* A selected actor can receive at most one event here. Negative
   health suppresses both the pending signal and its flag read. */
enum FcActiveEvent { FC_ACTIVE_NONE, FC_ACTIVE_DEATH, FC_ACTIVE_SIGNAL };
typedef struct {
    enum FcActiveEvent event;
    uint32_t flags;
} FcActiveUpdate;
FcActiveUpdate fc_active_update(uint16_t health,uint32_t flags);

/* A request checks the CPU first, then each matching player in order.
   Release checks just the first candidate and infers the other side. */
enum FcOrderOwner { FC_ORDER_NONE, FC_ORDER_CPU, FC_ORDER_FIRST, FC_ORDER_SECOND };
enum FcOrderOwner fc_request_owner(int cpu_matches,int (*player_matches)(unsigned));
enum FcOrderOwner fc_release_owner(int cpu_present,int first_match);
enum { FC_ORDER_CATEGORIES=4 };

/* Set after the ordered actor has joined the roster. A sweep must
   account for its order before it releases the actor's own resources. */
enum { FC_ACTOR_ORDERED=0x10000000u };
typedef struct { uint32_t index; int valid; } FcOrderCategory;
FcOrderCategory fc_order_category(uint8_t kind);

/* After the predicate accepts, account for the new actor before creation.
   The creation callback can change the action that runs afterwards. */
typedef struct {
    void *context;
    void (*set_remaining)(void *,uint16_t value);
    void (*increment_live)(void *);
    uint32_t (*mode)(void *);
    void (*account)(void *);
    void (*create)(void *);
    void (*action)(void *);
} FcActorOrder;

void fc_commit_order(const FcActorOrder *order,uint16_t remaining);
void fc_finish_order(const FcActorOrder *order);

/* Actors nominate a pair for a shape test or a nearest-neighbor update.
   The first actor keeps the flags sampled at the start of its row.
   Only the second actor's query bit is reread after the first callback.
   Geometry uses the pair mask assembled before either callback. */
enum {
    FC_PAIR_SHAPES=0x200, FC_PAIR_NEIGHBOR=0x2000, FC_PAIR_QUERY=0x800000,
    FC_PAIR_HISTORY=0x40000040u,  /* requires both bits, possibly from different actors */
    FC_PAIR_RANGE=0x4000, FC_PAIR_REMEMBER_RANGE=0x1800, /* world units */
    FC_PAIR_QUERY_METHOD=10, FC_PAIR_NEAREST_METHOD=13
};
static inline int fc_pair_candidate(uint32_t combined) {
    return (combined&(FC_PAIR_SHAPES|FC_PAIR_NEIGHBOR))!=0;
}

/* The same open boundary applies first to the horizontal gap and then
   to the 3D gap. The PC computes each difference modulo 2^32. */
static inline int fc_pair_in_range(uint32_t gap) {
    return (int32_t)gap<FC_PAIR_RANGE;
}
typedef struct {
    int remember, test_shapes;
    uint32_t nearest_gap;
} FcPairApproach;
static inline FcPairApproach fc_pair_approach(uint32_t combined,uint32_t gap) {
    int shapes=(combined&FC_PAIR_SHAPES)!=0;
    int remember=shapes && (combined&FC_PAIR_HISTORY)==FC_PAIR_HISTORY &&
                 (int32_t)gap<FC_PAIR_REMEMBER_RANGE;
    int overlap=shapes && (int32_t)gap<0;
    /* A failed shape test still counts as distance zero. A pair that
       only tracks neighbors retains the original signed gap. */
    return (FcPairApproach){remember,overlap,overlap?0:gap};
}

/* Each actor receives its own parts in the high half of the hit word. */
static inline uint32_t fc_pair_other_hit(uint32_t hit) {
    return (hit>>16)|(hit<<16);
}

#endif
