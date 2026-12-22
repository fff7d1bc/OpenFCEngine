#ifndef FC_NATIVE_PROJECTILE_H
#define FC_NATIVE_PROJECTILE_H
#include <stdint.h>
#include "gameplay/actors/actor_class.h"
#include "gameplay/combat/native_health.h"

/* Which actor selects the player effect bank? The original branch slot
   remains observable even when two classes use the same test. */
enum FcImpactRelation {
    FC_IMPACT_NONE, FC_IMPACT_DIRECT, FC_IMPACT_SPLIT_LINK, FC_IMPACT_SHOT_OR_MINE_LINK
};
typedef struct { unsigned slot; enum FcImpactRelation relation; } FcImpactLookup;
FcImpactLookup fc_impact_lookup(uint32_t actor_class);

/* Follow a single non-null link. A link to the player itself fails. */
static inline int fc_impact_link_matches(uint8_t linked_class) {
    return linked_class==FC_CLASS_PLAYER_PROXY;
}

enum {
    FC_IMPACT_EXPLICIT_ID=FC_ACTOR_SKIP_BANDS, FC_IMPACT_VARIANT_MODE=2, FC_IMPACT_CHANNELS=5
};
/* The damage packet packs marks into the high nibble of the actor's
   damage-kind byte. Restore channels 1..4. Channel zero is the fallback. */
static inline uint8_t fc_impact_damage_mask(uint8_t damage_kind) {
    return (damage_kind>>3)&0x1e;
}
enum FcImpactRoute { FC_IMPACT_ACTOR_EFFECT, FC_IMPACT_ALTERNATE_ONLY, FC_IMPACT_MASK };
enum FcImpactRoute fc_impact_route(uint32_t actor_flags,uint32_t mode);
int fc_impact_alternate(uint32_t flags,uint32_t channel,uint32_t variant);

/* A random choice may change the aggregate. Fetch the selected ID after
   the draw. Only the low bit of the result chooses the alternate ID. */
typedef uint32_t (*FcImpactDraw)(void *);
static inline int fc_impact_choose(uint32_t flags,uint32_t channel,uint32_t variant,
                                   FcImpactDraw draw,void *context) {
    return fc_impact_alternate(flags,channel,variant) && (draw(context)&1);
}

/* Request every masked channel in order. A nonzero ID counts even if
   effect allocation then fails. When all IDs were zero, try channel zero
   once more, with its own chance of a random choice. The cursor and
   selection marker are live caller state across effect callbacks. */
enum FcImpactPass { FC_IMPACT_SELECTED, FC_IMPACT_RETRY_ZERO };
typedef struct { uint16_t remaining; uint8_t channel; } FcImpactCursor;
typedef struct {
    void *context;
    void (*request)(void *,enum FcImpactPass pass);
    FcImpactCursor (*advance)(void *);
    int (*had_id)(void *);
} FcImpactChannels;
static inline void fc_impact_channels(uint16_t mask,const FcImpactChannels *channels) {
    FcImpactCursor cursor={mask,0};
    do {
        if (cursor.remaining&1) channels->request(channels->context,FC_IMPACT_SELECTED);
        cursor=channels->advance(channels->context);
    } while (cursor.channel<FC_IMPACT_CHANNELS);
    if (!channels->had_id(channels->context))
        channels->request(channels->context,FC_IMPACT_RETRY_ZERO);
}

/* Ordinary projectile subtypes are distinct from actor classes.
   A split changes the parent to subtype 3 even when no child survives. */
enum {
    FC_PROJECTILE_CHILD=3, FC_PROJECTILE_SPLIT=18, FC_PROJECTILE_FIELD=21,
    FC_FLIGHT_CHILDREN=3, FC_FLIGHT_VIEW_LIMIT=-0xec83,
    FC_FLIGHT_ENEMY_SCAN=255, FC_FLIGHT_GUIDANCE_TICKS=1500,
    FC_FLIGHT_DECAY_TICKS=300, FC_FLIGHT_SPIN=2,
    FC_FLIGHT_RELEASE_DISTANCE=8, FC_FLIGHT_PLAYER_DISTANCE=0x8000,
    FC_FLIGHT_BIAS_Y=0xa000, FC_FLIGHT_FIELD_NEAR=0x300, FC_FLIGHT_MIN_CLEARANCE=0x800
};
typedef struct { int exclude_previous, fallback_previous; } FcFlightCompanion;
int fc_flight_splits(uint8_t kind,uint32_t displacement);
FcFlightCompanion fc_flight_companion(unsigned index);
int fc_flight_out_of_range(uint32_t displacement,int16_t range);

enum FcGuidance {
    FC_GUIDANCE_STRAIGHT, FC_GUIDANCE_TRACK, FC_GUIDANCE_RISE,
    FC_GUIDANCE_BIASED, FC_GUIDANCE_REACQUIRE
};
/* A stopped projectile still publishes its pose and bound center. */
enum FcFlightStage {
    FC_FLIGHT_LIFT, FC_FLIGHT_TRACK, FC_FLIGHT_ADVANCE, FC_FLIGHT_ORIENT, FC_FLIGHT_CENTER
};
enum FcFlightStage fc_flight_stage(uint32_t mode);
enum FcFlightSteering { FC_FLIGHT_BLEND, FC_FLIGHT_ALIGN, FC_FLIGHT_RELEASE };
typedef struct { enum FcFlightSteering steering; uint32_t step; } FcFlightAim;
int fc_flight_predict(uint32_t target_id,uint32_t projectile_id);
FcFlightAim fc_flight_aim(uint32_t step,uint32_t distance);
typedef struct { uint32_t gap,raised_y; int raise; } FcFlightClearance;
FcFlightClearance fc_flight_clearance(uint32_t height,uint32_t field);

/* Game movement uses signed 32-bit intermediates with wrapped products.
   A single update can expire a timer once, even for a long step. */
typedef struct { uint32_t candidate,limit,bias; int capped; } FcFlightRate;
typedef struct { uint32_t speed,nominal,sign; } FcFlightDecay;
FcFlightDecay fc_flight_decay(uint32_t speed);
typedef struct { uint32_t vertical, bias, before_shift; } FcFlightLift;
typedef struct { uint32_t x,y,z; } FcFlightSpread;
FcFlightRate fc_flight_rate(uint32_t speed, uint32_t elapsed, uint32_t acceleration, uint32_t limit);
FcFlightLift fc_flight_lift(uint32_t vertical);
FcFlightSpread fc_flight_spread(unsigned index,uint32_t x,uint32_t y,uint32_t z);
uint32_t fc_flight_animation(unsigned mode,uint32_t speed,uint32_t elapsed);
uint32_t fc_flight_spin(uint32_t angle,uint32_t elapsed);
uint32_t fc_flight_midpoint(uint32_t previous,uint32_t current);

/* The lower bound replaces an inverted range with an 8/5 expansion.
   The original code publishes both the received and corrected bounds. */
typedef struct { uint32_t value, before_adjustment, correction; } FcAreaLimit;
FcAreaLimit fc_area_limit(uint16_t lower);
int fc_area_available(uint32_t now,uint32_t expires);

typedef enum {
    FC_REQUEST_MOVING, FC_REQUEST_ALTERNATE, FC_REQUEST_BURST,
    FC_REQUEST_TIMED, FC_REQUEST_DROP, FC_REQUEST_ARC,
    FC_REQUEST_AREA, FC_REQUEST_FLASH, FC_REQUEST_QUEUE, FC_REQUEST_DEFAULT
} FcRequest;
unsigned fc_request_selector(unsigned kind);
FcRequest fc_request_route(unsigned selector);
int fc_request_uses_direction(unsigned type);
int fc_request_uses_target(unsigned type);
uint32_t fc_request_options(uint8_t flags);
#endif
