#ifndef FC_SKY_CAPTAIN_RULES_H
#define FC_SKY_CAPTAIN_RULES_H

#include "sky_captain_mode.h"
#include "math/native_vector.h"
#include <stdbool.h>

/* A handle names a slot in this invocation. The generation is copied when
   the slot changes. An existing target can refer to an older generation. */
typedef struct { uint32_t handle, generation; } FcSkyRef;
typedef struct {
    FcSkyRef movement, weapon;
    uint8_t movement_state, selector;
    uint16_t selected_team, default_delay, delay;
} FcSkyTargets;

typedef enum {
    FC_SKY_KEEP, FC_SKY_AIM, FC_SKY_RESTORE_DELAY, FC_SKY_RESTORE_TEAM
} FcSkySelection;
FcSkySelection fc_sky_aim(FcSkyTargets *targets, FcSkyRef requested, uint8_t opponent);
bool fc_sky_move(FcSkyTargets *targets, FcSkyRef requested);
uint32_t fc_sky_midpoint(uint32_t home, uint32_t origin);

/* The suffixes are actor classes. FRIEND scores use the stored player
   start, HOME uses the home position, and the remaining ranks start from
   the captain's position. A replacement must beat its own rank's score. */
typedef enum {
    FC_SKY_FRIEND_5, FC_SKY_FRIEND_28, FC_SKY_FRIEND_9_HIGH,
    FC_SKY_HOME_5, FC_SKY_HOME_28, FC_SKY_HOME_9_HIGH, FC_SKY_HOME_9_LOW,
    FC_SKY_PLAYER, FC_SKY_OP_5, FC_SKY_OP_28, FC_SKY_OP_9_LOW, FC_SKY_OP_9_HIGH,
    FC_SKY_OP_36, FC_SKY_NEUTRAL_36, FC_SKY_CANDIDATES,
    FC_SKY_PRIMARY, FC_SKY_PLAYER_OVERRIDE, FC_SKY_NO_TARGET
} FcSkyChoice;

typedef enum {
    FC_SKY_JITTER, FC_SKY_DEFEND_AIR, FC_SKY_DEFEND_POST, FC_SKY_SPECIAL,
    FC_SKY_ESCORT_GROUND, FC_SKY_ESCORT_AIR, FC_SKY_PATROL_GROUND,
    FC_SKY_PATROL_HOME, FC_SKY_PATROL_AIR
} FcSkyDraw;
/* Ranks retain signed distance and priority scores for one decision. */
typedef struct { uint32_t handle; int32_t score; } FcSkyRank;
/* The scan runs in roster order. Weight is added on an improvement
   for friends, and on every qualifying class 8 sighting at home. */
typedef struct { FcSkyChoice slot; uint8_t weight; } FcSkySight;
FcSkySight fc_sky_friendly(uint8_t kind, uint8_t damage_kind, int32_t distance);
FcSkySight fc_sky_home(uint8_t kind, uint8_t damage_kind, int32_t distance, bool own);
FcSkyChoice fc_sky_heavy_opponent(uint8_t damage_kind);
uint32_t fc_sky_opponent_score(uint32_t dx, uint32_t dz, uint32_t difficulty);
uint32_t fc_sky_capture_score(uint32_t previous, uint32_t random);
uint8_t fc_sky_after_scan(uint8_t mode, bool attacked, int32_t home_count);
uint8_t fc_sky_after_threats(uint8_t mode, int32_t threats);
FcSkyChoice fc_sky_protect(FcSkyRank dreadnought, FcSkyRank tank, int32_t home_count);
FcSkyChoice fc_sky_escort(FcSkyRank dreadnought, FcSkyRank tank);
typedef struct { int32_t requested, required; } FcSkyBatch;
enum { FC_SKY_OUTPOST_PRICE=30, FC_SKY_SPECIAL_PRICE=50,
       FC_SKY_UNIT_LIMIT=20, FC_SKY_OUTPOSTS=4 };
/* The number in the queue is a reservation, before the script admits an
   actual actor. Check available funds only after the minimum is met. */
typedef struct {
    int32_t capacity, units, minimum;
    uint32_t cost;
    bool patrol;
} FcSkyReservation;
typedef struct {
    uint32_t available, cost;
    bool limited;
    int32_t units;
} FcSkyPostDefense;
FcSkyReservation fc_sky_reservation(FcSkyDraw kind, int32_t difficulty,
                                    uint32_t random, uint32_t event, int32_t reserved);
uint32_t fc_sky_price(uint32_t units, bool outpost);
bool fc_sky_bypass_counter(unsigned policy,int32_t difficulty);
typedef struct { uint32_t minimum; int32_t capacity; bool allowed; } FcSkyPatrolGate;
FcSkyPatrolGate fc_sky_patrol_gate(uint32_t difficulty,int32_t reserved);
int32_t fc_sky_seed_air(uint32_t random,int32_t reserved,int32_t funds);
/* One paid request for the mission script. The spawn point owns its
   separate capacity test and the live actor count. */
typedef struct { uint32_t balance; bool paid; } FcSkyPatrolOrder;
FcSkyPatrolOrder fc_sky_patrol_special(uint32_t funds);
bool fc_sky_defense_special(uint32_t funds,uint32_t random);
/* An unoccupied slot has no score to read. Only inspect the ranks needed. */
bool fc_sky_ground_alert(int32_t difficulty,const FcSkyRank *ranks,
                         FcSkyRank (*read_rank)(const FcSkyRank *ranks,FcSkyChoice key));
FcSkyPostDefense fc_sky_post_defense(uint32_t random,int32_t count,int32_t funds);
/* Keep signed comparisons and modulo-word arithmetic distinct. */
static inline int32_t fc_sky_signed(uint32_t bits) {
    return bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)~bits;
}
int32_t fc_sky_planar(uint32_t dx, uint32_t dz);
uint32_t fc_sky_square(uint32_t delta);
bool fc_sky_improves(uint32_t handle, int32_t incumbent, int32_t score);
bool fc_sky_reachable(int32_t distance, int32_t range);
/* A turret can win its place in the priority order, or be picked as a
   fallback after every score misses. The course decision needs both
   the choice and the reason, even when the same turret wins. */
typedef struct {
    FcSkyChoice target;
    bool fallback;
} FcSkyPursuit;
enum {
    FC_SKY_PLAYER_SCORE_LIMIT=0x50000,
    FC_SKY_NEUTRAL_TURRET_SCORE_LIMIT=0x60000,
    FC_SKY_ENEMY_TURRET_SCORE_LIMIT=0x50000
};
bool fc_sky_wounded(int16_t player_health, int16_t maximum);
FcSkyPursuit fc_sky_pursuit(const FcSkyRank *ranks, bool player_wounded);
bool fc_sky_keep_aim(uint32_t aim, uint32_t player, const FcSkyRank *ranks,
                     uint32_t (*candidate)(const FcSkyRank *ranks,FcSkyChoice key));
int32_t fc_sky_capacity(int32_t count);
int32_t fc_sky_limit(int32_t requested, int32_t count);
FcSkyBatch fc_sky_batch(FcSkyDraw kind, int32_t difficulty, uint32_t random, uint32_t event);
int32_t fc_sky_defend_air(int32_t quarter, uint32_t random, int32_t count, int32_t funds);
int32_t fc_sky_defend_post(uint32_t random, int32_t count, int32_t funds);
unsigned fc_sky_claim_slot(unsigned policy, unsigned index);
enum FcSkyPostAction { FC_POST_OWNED, FC_POST_MISSED, FC_POST_CLAIM };
enum FcSkyPostAction fc_sky_post_action(uint32_t owner,int32_t funds,int32_t threshold);
uint32_t fc_sky_debit(uint32_t funds, uint32_t cost);

#endif
