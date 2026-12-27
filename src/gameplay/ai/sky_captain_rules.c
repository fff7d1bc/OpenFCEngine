/* Sky Captain ranks the actors found by scan_targets in sky_captain.c.
   The player may attract fire even while the captain follows another actor.
   Orders reserve units. The mission scripts and spawners handle creation. */
#include "gameplay/actors/actor_class.h"
#include "sky_captain_rules.h"
#include "math/native_integer.h"
#include <stddef.h>

static int32_t minimum(int32_t x, int32_t y) { return x < y ? x : y; }

int32_t fc_sky_planar(uint32_t dx, uint32_t dz) {
    /* Approximate distance as the longer side plus half the shorter
       side, rounding up. The comparison is signed even when one
       magnitude is the exceptional bit pattern for INT32_MIN. */
    dx = fc_magnitude32(dx);
    dz = fc_magnitude32(dz);
    int32_t minor = minimum(fc_sky_signed(dx), fc_sky_signed(dz));
    return fc_sky_signed(dx + dz - (uint32_t)(minor / 2));
}

FcSkySelection fc_sky_aim(FcSkyTargets *targets, FcSkyRef requested, uint8_t opponent) {
    if (requested.handle) {
        if (targets->weapon.handle == requested.handle) return FC_SKY_KEEP;
        targets->weapon = requested;
        return FC_SKY_AIM;
    }
    /* Restore acquisition settings while retaining the existing weapon target. */
    targets->delay = targets->default_delay;
    if (targets->selector == 4) return FC_SKY_RESTORE_DELAY;
    targets->selector = 4;
    targets->selected_team = opponent;
    return FC_SKY_RESTORE_TEAM;
}

bool fc_sky_move(FcSkyTargets *targets, FcSkyRef requested) {
    if (!requested.handle) return false;
    targets->movement_state = 0;
    if (requested.handle == targets->movement.handle) return false;
    targets->movement = requested;
    return true;
}

uint32_t fc_sky_midpoint(uint32_t home, uint32_t origin) {
    return home + fc_shift_signed(origin - home, 1);
}

/* Stock Precinct Assault uses class 5 for tanks and class 28 for
   Dreadnoughts. Other missions supply their own actors. The scan measures
   friendly units from the stored player start, threats from home and
   opponents from Sky Captain's current position. Distances are signed
   16.16. Only class 9 uses the whole damage-kind byte as a category. */
enum {
    ESCORT_TANK_RANGE = 0x68000, ESCORT_DREADNOUGHT_RANGE = 0x78000,
    HOME_TANK_RANGE = 0x80000, HOME_DREADNOUGHT_RANGE = 0x90000,
    HOME_COUNT_RANGE = 0x200000, HOME_QUOTA = 10, HEAVY_SPLIT = 10
};

FcSkySight fc_sky_friendly(uint8_t kind, uint8_t damage_kind, int32_t distance) {
    if (kind == FC_CLASS_ANIMATED && distance <= ESCORT_TANK_RANGE)
        return (FcSkySight){FC_SKY_FRIEND_5, 1};
    if (kind == FC_CLASS_SQUAD && distance <= ESCORT_DREADNOUGHT_RANGE)
        return (FcSkySight){FC_SKY_FRIEND_28, 10};
    if (kind == FC_CLASS_AIRCRAFT && damage_kind >= HEAVY_SPLIT)
        return (FcSkySight){FC_SKY_FRIEND_9_HIGH, 0};
    return (FcSkySight){FC_SKY_NO_TARGET, 0};
}

FcSkySight fc_sky_home(uint8_t kind, uint8_t damage_kind, int32_t distance, bool own) {
    if (kind == FC_CLASS_ANIMATED && distance <= HOME_TANK_RANGE)
        return (FcSkySight){FC_SKY_HOME_5, 0};
    if (kind == FC_CLASS_SQUAD && distance <= HOME_DREADNOUGHT_RANGE)
        return (FcSkySight){FC_SKY_HOME_28, 0};
    if (kind == FC_CLASS_AIRCRAFT)
        return (FcSkySight){damage_kind < HEAVY_SPLIT ? FC_SKY_HOME_9_LOW : FC_SKY_HOME_9_HIGH, 0};
    return (FcSkySight){FC_SKY_NO_TARGET, kind == FC_CLASS_TURRET && own && distance < HOME_COUNT_RANGE};
}

FcSkyChoice fc_sky_heavy_opponent(uint8_t damage_kind) {
    return damage_kind < HEAVY_SPLIT ? FC_SKY_OP_9_LOW : FC_SKY_OP_9_HIGH;
}

uint32_t fc_sky_opponent_score(uint32_t dx, uint32_t dz, uint32_t difficulty) {
    /* Internal difficulty is zero based. Addition wraps before comparison. */
    return ((9u - difficulty) << 12) + (uint32_t)fc_sky_planar(dx, dz);
}

uint32_t fc_sky_capture_score(uint32_t previous, uint32_t random) {
    /* A losing challenger still leaves the incumbent's new score in place. */
    return previous + (random & 0x3fffu);
}

uint8_t fc_sky_after_scan(uint8_t mode, bool attacked, int32_t home_count) {
    if (attacked || (mode != FC_SKY_ESCORT && home_count < HOME_QUOTA))
        return FC_SKY_DEFEND;
    return mode;
}

uint8_t fc_sky_after_threats(uint8_t mode, int32_t threats) {
    if (mode != FC_SKY_DEFEND && threats >= 2) return FC_SKY_ESCORT;
    return mode;
}

/* Home defense chooses the closer unit. A tie favors the Dreadnought. */
FcSkyChoice fc_sky_protect(FcSkyRank dreadnought, FcSkyRank tank, int32_t home_count) {
    if (dreadnought.handle && (!tank.handle || dreadnought.score <= tank.score)) return FC_SKY_HOME_28;
    if (tank.handle) return FC_SKY_HOME_5;
    return home_count < HOME_QUOTA ? FC_SKY_PLAYER : FC_SKY_NO_TARGET;
}

FcSkyChoice fc_sky_escort(FcSkyRank dreadnought, FcSkyRank tank) {
    /* The outer edge counts in the scan, but cannot start an escort. */
    if (dreadnought.handle && dreadnought.score < ESCORT_DREADNOUGHT_RANGE) return FC_SKY_FRIEND_28;
    if (tank.handle && tank.score < ESCORT_TANK_RANGE) return FC_SKY_FRIEND_5;
    return FC_SKY_NO_TARGET;
}

bool fc_sky_improves(uint32_t handle, int32_t incumbent, int32_t score) {
    return !handle || score < incumbent;
}
bool fc_sky_reachable(int32_t distance, int32_t range) {
    return distance < range;
}

uint32_t fc_sky_square(uint32_t delta) {
    return fc_fixed_product(delta,delta);
}

/* Patrol checks the player's health here. Sky Captain's own recovery
   threshold is fc_flight_threshold. A quarter is already too healthy. */
bool fc_sky_wounded(int16_t player_health, int16_t maximum) {
    return player_health < fc_sky_signed(fc_shift_signed((uint32_t)maximum, 2));
}

/* Keep aim on the selected player, Dreadnought or tank. Read the scan
   slots in that order and stop at the first match. */
bool fc_sky_keep_aim(uint32_t aim, uint32_t player, const FcSkyRank *ranks,
                     uint32_t (*candidate)(const FcSkyRank *ranks,FcSkyChoice key)) {
    return aim && (aim == player || aim == candidate(ranks,FC_SKY_OP_28) || aim == candidate(ranks,FC_SKY_OP_5));
}

/* First qualifying rank wins, even if a later actor is closer. Scores
   can include a difficulty adjustment. A class 36 turret can still be the
   fallback beyond every cutoff. The caller considers aim afterward. */
FcSkyPursuit fc_sky_pursuit(const FcSkyRank *ranks, bool player_wounded) {
    static const struct { FcSkyChoice key; int32_t limit; } order[] = {
        {FC_SKY_PLAYER, FC_SKY_PLAYER_SCORE_LIMIT}, {FC_SKY_OP_28, 0x50000},
        {FC_SKY_OP_5, 0x40000}, {FC_SKY_NEUTRAL_36, FC_SKY_NEUTRAL_TURRET_SCORE_LIMIT},
        {FC_SKY_OP_9_LOW, 0x30000}, {FC_SKY_OP_36, FC_SKY_ENEMY_TURRET_SCORE_LIMIT},
        {FC_SKY_OP_9_HIGH, 0x30000}
    };
    for (unsigned i = 0; i < sizeof order / sizeof *order; ++i) {
        FcSkyChoice k = order[i].key;
        if (k == FC_SKY_PLAYER && !player_wounded) continue;
        if (ranks[k].handle && ranks[k].score < order[i].limit)
            return (FcSkyPursuit){k, false};
    }
    if (ranks[FC_SKY_NEUTRAL_36].handle) return (FcSkyPursuit){FC_SKY_NEUTRAL_36, true};
    if (ranks[FC_SKY_OP_36].handle) return (FcSkyPursuit){FC_SKY_OP_36, true};
    return (FcSkyPursuit){FC_SKY_NO_TARGET, false};
}

uint32_t fc_sky_debit(uint32_t funds, uint32_t cost) {
    return funds - cost;
}

unsigned fc_sky_claim_slot(unsigned policy, unsigned index) {
    /* Walk the four slots backwards. The alternate policy starts at 1. */
    return ((policy == 1 ? 1u : 3u) - index) & 3u;
}
/* Only a neutral post visited with too little money counts as missed.
   The threshold comes from the current scan. A resumed scan still pays
   the fixed price, even when it brings a different threshold. */
enum FcSkyPostAction fc_sky_post_action(uint32_t owner,int32_t funds,int32_t threshold) {
    if (owner) return FC_POST_OWNED;
    return funds<threshold ? FC_POST_MISSED : FC_POST_CLAIM;
}

int32_t fc_sky_capacity(int32_t count) { return fc_sky_signed(FC_SKY_UNIT_LIMIT - (uint32_t)count); }
static int32_t quarter(int32_t difficulty) {
    return fc_sky_signed(fc_shift_signed((uint32_t)difficulty, 2));
}

int32_t fc_sky_limit(int32_t requested, int32_t count) {
    return minimum(requested, fc_sky_capacity(count));
}

FcSkyBatch fc_sky_batch(FcSkyDraw kind, int32_t difficulty, uint32_t random, uint32_t event) {
    uint32_t base = (uint32_t)difficulty + 6u;
    if (kind == FC_SKY_PATROL_HOME) {
        uint32_t n = base + (random & 3) + (event == 4 ? 6u : 0u);
        return (FcSkyBatch){fc_sky_signed(n), fc_sky_signed(base)};
    }
    bool air = kind == FC_SKY_ESCORT_AIR;
    uint32_t required = kind == FC_SKY_PATROL_GROUND ? base : air ? 4u : 7u;
    uint32_t n = (random & (air ? 3u : 7u)) + required - 2u + (uint32_t)quarter(difficulty);
    return (FcSkyBatch){fc_sky_signed(n), fc_sky_signed(required)};
}

uint32_t fc_sky_price(uint32_t units, bool outpost) {
    return outpost ? units * 2u : units;
}

FcSkyReservation fc_sky_reservation(FcSkyDraw kind, int32_t difficulty,
                                    uint32_t random, uint32_t event, int32_t reserved) {
    FcSkyBatch batch = fc_sky_batch(kind,difficulty,random,event);
    int32_t capacity = fc_sky_capacity(reserved);
    int32_t n = minimum(batch.requested,capacity);
    return (FcSkyReservation){
        .capacity=capacity, .units=n, .minimum=batch.required,
        .cost=fc_sky_price((uint32_t)n,kind!=FC_SKY_PATROL_HOME),
        .patrol=kind==FC_SKY_PATROL_HOME || kind==FC_SKY_PATROL_GROUND
    };
}

bool fc_sky_bypass_counter(unsigned policy,int32_t difficulty) {
    return (policy==1 && difficulty<8) || (!policy && difficulty<6);
}
FcSkyPatrolGate fc_sky_patrol_gate(uint32_t difficulty,int32_t reserved) {
    uint32_t minimum = difficulty+6u;
    int32_t capacity = fc_sky_capacity(reserved);
    return (FcSkyPatrolGate){minimum,capacity,fc_sky_signed(minimum)<=capacity};
}
int32_t fc_sky_seed_air(uint32_t random,int32_t reserved,int32_t funds) {
    int32_t proposed = 1+(int32_t)(random&1);
    return minimum(fc_sky_limit(proposed,reserved),funds);
}

/* With no qualifying friendly Dreadnought, patrol checks the signed
   balance and can spend exactly the price. */
FcSkyPatrolOrder fc_sky_patrol_special(uint32_t funds) {
    if (fc_sky_signed(funds) < FC_SKY_SPECIAL_PRICE)
        return (FcSkyPatrolOrder){funds, false};
    return (FcSkyPatrolOrder){fc_sky_debit(funds, FC_SKY_SPECIAL_PRICE), true};
}

/* The Sky Fortress threshold uses an unsigned balance and a strict inequality.
   Keep the draw at the call site so an empty wallet still consumes it. */
bool fc_sky_defense_special(uint32_t funds,uint32_t random) {
    return funds > 65u+(random&7);
}

/* Stock level 10 is stored as 9. This alert uses stricter thresholds
   than the initial home scan. The caller still checks capacity and
   funds. Consult the tank only if no Dreadnought qualifies. */
bool fc_sky_ground_alert(int32_t difficulty,const FcSkyRank *ranks,
                         FcSkyRank (*read_rank)(const FcSkyRank *ranks,FcSkyChoice key)) {
    enum { ALERT_LEVEL=9, DREADNOUGHT_LIMIT=0x24000, TANK_LIMIT=0x20000 };
    if (difficulty < ALERT_LEVEL) return false;
    FcSkyRank dreadnought = read_rank(ranks,FC_SKY_HOME_28);
    if (dreadnought.handle && dreadnought.score < DREADNOUGHT_LIMIT) return true;
    FcSkyRank tank = read_rank(ranks,FC_SKY_HOME_5);
    return tank.handle && tank.score < TANK_LIMIT;
}

int32_t fc_sky_defend_air(int32_t q, uint32_t random, int32_t count, int32_t funds) {
    int32_t n = (int32_t)(random & 3) + 4 + q;
    /* The adjustment is applied after both limits. */
    return fc_sky_signed((uint32_t)minimum(fc_sky_limit(n, count), funds) - 4u + 2u * (uint32_t)q);
}
FcSkyPostDefense fc_sky_post_defense(uint32_t random,int32_t count,int32_t funds) {
    int32_t n = fc_sky_limit((int32_t)(random&3),count);
    uint32_t cost = fc_sky_price((uint32_t)n,true);
    int32_t available = fc_sky_signed((uint32_t)funds-5u);
    bool limited = fc_sky_signed(cost)>available;
    /* Truncate the half-balance toward zero even below the reserve. */
    return (FcSkyPostDefense){(uint32_t)available,cost,limited,limited?available/2:n};
}
int32_t fc_sky_defend_post(uint32_t random, int32_t count, int32_t funds) {
    return fc_sky_post_defense(random,count,funds).units;
}
