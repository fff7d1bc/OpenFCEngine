#ifndef FC_NATIVE_COMPOUND_H
#define FC_NATIVE_COMPOUND_H
#include <stdint.h>

/* The end guard can be set during initialization. A guarded actor
   skips the entire request, including the flag write. */
typedef struct { uint32_t flags; int start; } FcActorEnd;
FcActorEnd fc_actor_end(uint32_t flags);

/* A tag alone still requests a lookup of identity zero. */
typedef struct { uint32_t identity; int lookup; } FcKillerLookup;
FcKillerLookup fc_killer_lookup(uint32_t tagged);

uint32_t fc_patrol_limit(uint16_t value);
int fc_patrol_redirect(uint32_t order);
uint32_t fc_patrol_command(uint32_t movement,unsigned command);
uint32_t fc_patrol_cost(int16_t x,int16_t z,int16_t tx,int16_t tz);

unsigned fc_deployment_clip(unsigned state);
int fc_deployment_jitter(unsigned state,uint32_t flags,unsigned delay);
int fc_deployment_request(unsigned enabled,unsigned state);

uint32_t fc_component_rate(int16_t value,int divisor);

uint32_t fc_component_tint(uint32_t parent,uint32_t child);

typedef struct {
    uint32_t sign, magnitude, step;
} FcDeploymentTurn;

FcDeploymentTurn fc_deployment_turn(uint32_t wanted,uint32_t current,uint32_t elapsed);
uint32_t fc_deployment_interval(uint32_t elapsed,unsigned rate);
typedef struct {
    uint32_t scale, fraction;
} FcDeploymentPosition;
FcDeploymentPosition fc_deployment_position(uint32_t distance,uint32_t span);

int fc_patrol_can_engage(unsigned mode);

/* Class 26. An attack can continue on the next clip. The comparison
   uses the full index even though the request came from a byte. */
int fc_patrol_keeps_action(uint8_t requested,uint8_t attack);

/* Outside an action, modes 7 and 8 skip both speed scaling and the
   ordinary cadence update. Only mode 7 skips movement. */
int fc_patrol_speed_and_cadence(unsigned mode);

enum FcPatrolEvent {
    FC_PATROL_NO_EVENT, FC_PATROL_CHECK_CADENCE=1,
    FC_PATROL_DISPATCH=2, FC_PATROL_END=3
};
/* Pass the remaining word after removing the clip completion bit.
   The caller advances six bits after each check. */
enum FcPatrolEvent fc_patrol_clip_event(uint32_t pending);
#endif
