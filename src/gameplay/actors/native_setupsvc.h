#ifndef FC_NATIVE_SETUPSVC_H
#define FC_NATIVE_SETUPSVC_H
#include <stdint.h>
#include "gameplay/weapons/native_weapon.h"

/* Pickups, supply pads, switches and life triggers share these authored
   conditions. Unknown codes compare the player-check request directly. */
enum FcUseCondition {
    FC_USE_CLASS=1, FC_USE_NUMBER=2, FC_USE_GROUP=3, FC_USE_TEAM=4,
    FC_USE_TEAM_MASK=5, FC_USE_REQUEST=6, FC_USE_PROXY_SHOT=7, FC_USE_PROXY_AS_PLAYER=8
};
enum FcUseCondition fc_use_condition(uint8_t code);
uint8_t fc_use_class_with_proxy(uint8_t actor_class);
int fc_use_accepts_number(uint8_t actor_class);
uint32_t fc_use_team_mask(uint32_t target,uint8_t team);

/* Actor numbers retain both tag bits. The request keeps all 32 bits
   when used as a value. Only the target is a signed halfword. After
   a match, only the request's low byte controls the player scan. */
static inline int fc_use_matches(uint32_t value,int16_t target) {
    return value==(uint32_t)target;
}
static inline int fc_use_checks_players(uint32_t request) {
    return (uint8_t)request!=0;
}

/* A projectile test takes the place of both the value comparison and
   the player check. A missing source supplies class zero. */
int fc_use_proxy_shot(uint8_t actor_class,uint32_t actor,uint8_t (*source_class)(uint32_t));

/* Slot identities are live. A matching player can change before we
   inspect the slot again. The second reader treats an empty slot as clear. */
typedef struct {
    uint32_t (*occupant)(unsigned slot);
    int (*blocked)(unsigned slot);
} FcUsePlayers;
int fc_use_players_ready(uint32_t actor,uint8_t actor_class,const FcUsePlayers *players);

/* A hit at zero health can still provoke a response. Stop before even
   looking for the attacker if the rig has gone below zero. */
static inline int fc_rig_can_react(int16_t health) { return health>=0; }
enum { FC_RIG_RETREAT_MODE=2, FC_RIG_HOLD_TARGET_MODE=4, FC_RIG_NO_RETREAT=0x02 };
enum FcRigAction { FC_RIG_KEEP, FC_RIG_ENGAGE, FC_RIG_RETARGET, FC_RIG_RETREAT };
enum FcRigSlot { FC_RIG_NO_CHECK, FC_RIG_CURRENT, FC_RIG_SAVED };
typedef struct {
    enum FcRigAction action;
    enum FcRigSlot check;
} FcRigResponse;
FcRigResponse fc_rig_response(int16_t health,uint8_t mode,uint8_t policy);

/* A slot check only reads priority bytes when occupied. Both masked
   priorities are visible to the action that follows the comparison. */
typedef struct { uint8_t attacker,incumbent; int accept; } FcRigPriority;
FcRigPriority fc_rig_priority(enum FcRigSlot slot,int occupied,uint8_t attacker,uint8_t incumbent);
static inline uint32_t fc_rig_retreat_flags(uint32_t flags) {
    return (flags&~0x0f000000u)|0x0a000000u;
}

enum {
    FC_PICKUP_HEALTH=0x20000, FC_PICKUP_BLINK=0x40000, FC_PICKUP_PROTECTION=0x80000,
    FC_PICKUP_IMMEDIATE=0x1000000, FC_PICKUP_ONCE=0x2000000,
    FC_PICKUP_NOTIFY_RANGE=0x3000
};

/* Item setup publishes the signed interval before clamping it to one. */
typedef struct {
    uint32_t scale,product,ticks;
    int clamp;
} FcPickupPeriod;
FcPickupPeriod fc_pickup_period(uint32_t rate);

/* The accumulated time is already wrapped to one word and published.
   The caller reads the period only after that store. */
typedef struct {
    uint32_t count,remaining;
    int due;
} FcPickupStep;
FcPickupStep fc_pickup_step(uint32_t accrued,uint32_t period);

enum FcPickupRecipient { FC_PICKUP_NONE, FC_PICKUP_SHARED_HEALTH, FC_PICKUP_PERSONAL };
static inline int fc_pickup_can_share(int32_t players) { return players>1; }
enum FcPickupRecipient fc_pickup_recipient(int collector,int32_t players,uint32_t mode);

typedef struct {
    uint32_t health,ammo;
    int full_health;
} FcPickupAmount;
FcPickupAmount fc_pickup_amount(int immediate,uint32_t amount,uint32_t periods);

typedef struct { uint16_t blink,protection; } FcPickupTimers;
FcPickupTimers fc_pickup_timers(uint32_t payload);

/* Refill calls can change what the boost pass will see. The remaining
   mask still includes the current slot when a supply is delivered.
   Return the final boost cursor, zero for an empty boost mask. */
typedef struct {
    void *context;
    uint32_t (*payload)(void *);
    void (*supply)(void *,enum FcAmmoBank bank,unsigned slot,unsigned remaining);
} FcPickupSupplies;
unsigned fc_pickup_supplies(uint32_t payload,const FcPickupSupplies *ops);

enum FcSurfaceAction { FC_SURFACE_WAIT, FC_SURFACE_SHOW, FC_SURFACE_EXPIRE };
enum FcSurfaceAction fc_video_surface_action(int seen,int frame,int same_stream);

/* Sky Captain uses a zero-based level. Read it again for each stage.
   The equipment base is published before consulting the level. Zero
   second_bits leaves that base in place without another write. */
enum { FC_CAPTAIN_LAST_LEVEL=9 };
enum FcCaptainScale { FC_CAPTAIN_REDUCE, FC_CAPTAIN_UNSCALED, FC_CAPTAIN_RAISE };
typedef struct {
    uint16_t first_bits,second_bits;
    uint32_t speed_delta;
    enum FcCaptainScale health;
} FcCaptainDifficulty;
uint16_t fc_captain_base_flags(uint16_t flags);
FcCaptainDifficulty fc_captain_difficulty(int32_t level);

/* Scaling replaces both maximum and current with the same halfword.
   An unscaled level skips the pair entirely. The high-level bonus
   uses a fresh halfword level after the full-width threshold check. */
typedef struct {
    uint32_t steps;
    int16_t portion;
    uint16_t value;
} FcCaptainHealth;
FcCaptainHealth fc_captain_health(enum FcCaptainScale scale,uint32_t level,int16_t maximum);

typedef struct {
    uint32_t ground,air;
    int write_air;
} FcHomeForces;
FcHomeForces fc_initial_home_forces(unsigned difficulty,uint32_t draw);
#endif
