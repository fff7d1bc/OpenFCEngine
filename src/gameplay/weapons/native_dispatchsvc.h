#ifndef FC_NATIVE_DISPATCHSVC_H
#define FC_NATIVE_DISPATCHSVC_H
#include <stdint.h>
#include "math/native_integer.h"

/* The descriptor chooses how an actor starts a shot. Different kinds can
   aim the same way while leaving a distinct selector for the next stage.
   An unknown kind goes directly to spread with the owner still held. */
enum FcShotAim {
    FC_SHOT_TARGET, FC_SHOT_LEAD, FC_SHOT_SPLIT, FC_SHOT_SHELL_BURST, FC_SHOT_SPAWN_SEVEN,
    FC_SHOT_FORWARD, FC_SHOT_MOVING_MINE, FC_SHOT_REUSE_DIRECTION, FC_SHOT_SPREAD
};
enum { FC_SHOT_UNCLASSIFIED=UINT8_MAX };
typedef struct { enum FcShotAim aim; uint8_t selector; } FcShotRoute;

static inline FcShotRoute fc_actor_shot_route(uint8_t kind) {
    if (kind>=9 && kind<=14) return (FcShotRoute){FC_SHOT_TARGET,8};
    if (kind>=17 && kind<=19) return (FcShotRoute){FC_SHOT_TARGET,9};
    switch (kind) {
    case 1: case 3: return (FcShotRoute){FC_SHOT_TARGET,kind-1};
    case 2: return (FcShotRoute){FC_SHOT_LEAD,1};
    case 4: return (FcShotRoute){FC_SHOT_SPLIT,3};
    case 5: return (FcShotRoute){FC_SHOT_SHELL_BURST,4};
    case 6: return (FcShotRoute){FC_SHOT_SPAWN_SEVEN,5};
    case 7: return (FcShotRoute){FC_SHOT_FORWARD,6};
    case 8: return (FcShotRoute){FC_SHOT_MOVING_MINE,7};
    case 15: case 16: return (FcShotRoute){FC_SHOT_REUSE_DIRECTION,12};
    case 20: return (FcShotRoute){FC_SHOT_SPLIT,10};
    case 21: return (FcShotRoute){FC_SHOT_TARGET,11};
    default: return (FcShotRoute){FC_SHOT_SPREAD,FC_SHOT_UNCLASSIFIED};
    }
}

/* Cadence flags. A set direction bit rejects that part of the arc.
   The strict check uses a separate cutoff and overrides those bits. */
enum {
    FC_AIM_FRONT=1, FC_AIM_REAR=2, FC_AIM_SIDE=4,
    FC_AIM_JITTER_Y=8, FC_AIM_JITTER_XZ=16, FC_AIM_STRICT=0x800,
    FC_AIM_CHECKS=FC_AIM_FRONT|FC_AIM_REAR|FC_AIM_SIDE|FC_AIM_STRICT
};
/* Strict shots skip classification, so they leave the direction unset. */
typedef struct { uint32_t direction; int rejected; } FcShotAlignment;
FcShotAlignment fc_action_alignment(uint16_t flags,int32_t dot);
uint32_t fc_action_packet(uint32_t mode);
uint32_t fc_action_forward(uint32_t direction,uint32_t length);

/* Only a custom effect supplies a socket. Actor shots check the weapon
   spread even with a custom effect. A player's custom effect bypasses
   that field, and an ordinary segment ends at the target center. */
enum {
    FC_ACTION_STRAND=11, FC_ACTION_SEGMENT=12, FC_ACTION_POINT=14,
    FC_STRAND_EFFECT=0x58, FC_STRAND_LAST_SOCKET=3, FC_STRAND_ZERO_END_WIDTH=8
};
enum FcShotSource { FC_SHOT_BY_ACTOR, FC_SHOT_BY_PLAYER };
enum FcShotEndpoint {
    FC_ENDPOINT_FORWARD, FC_ENDPOINT_SOCKET, FC_ENDPOINT_CENTER,
    FC_ENDPOINT_WEAPON, FC_ENDPOINT_EFFECT
};
typedef struct {
    int targeted,custom;
    uint8_t socket,kind;
} FcShotTarget;
static inline enum FcShotEndpoint fc_action_endpoint(enum FcShotSource source,FcShotTarget target) {
    if (!target.targeted) return FC_ENDPOINT_FORWARD;
    if (target.custom && target.socket<=FC_STRAND_LAST_SOCKET) return FC_ENDPOINT_SOCKET;
    if (source==FC_SHOT_BY_PLAYER) {
        if (target.custom) return FC_ENDPOINT_EFFECT;
        if (target.kind==FC_ACTION_SEGMENT) return FC_ENDPOINT_CENTER;
    }
    return FC_ENDPOINT_WEAPON;
}

/* Signed weapon spread is already in world units. Zero falls through to
   the effect or half the target radius. Effect zero is literal and only
   negative effect sizes request a half-radius. */
enum FcScatterScale { FC_SCATTER_WEAPON, FC_SCATTER_EFFECT, FC_SCATTER_HALF };
static inline enum FcScatterScale fc_action_spread(int16_t spread,int custom) {
    if (spread) return FC_SCATTER_WEAPON;
    return custom ? FC_SCATTER_EFFECT : FC_SCATTER_HALF;
}
typedef struct { uint32_t radius,carry; } FcHalfRadius;
static inline FcHalfRadius fc_action_half_radius(uint32_t size) {
    return (FcHalfRadius){fc_asr32(size,1),size&1};
}
typedef struct { int use_target; uint32_t radius; } FcEffectRadius;
static inline FcEffectRadius fc_action_effect_radius(int16_t size) {
    if (size<0) return (FcEffectRadius){1,0};
    return (FcEffectRadius){0,(uint32_t)size<<4};
}

typedef struct {
    uint32_t sine,cosine,plane,side;  /* intermediate values also kept by the caller */
    uint32_t x,y,z;
} FcShotScatter;
FcShotScatter fc_action_scatter(uint32_t radius,uint32_t sine,uint32_t cosine,
                                uint32_t second_sine,uint32_t second_cosine);

typedef struct { uint32_t distance,limit; int clamp; } FcShotReach;
FcShotReach fc_action_reach(uint32_t distance_squared,int16_t length);
static inline int fc_action_reverse(uint32_t dot) {
    return (int32_t)dot<0;
}
#endif
