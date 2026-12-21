#ifndef FC_NATIVE_ROUTERSVC_H
#define FC_NATIVE_ROUTERSVC_H
#include <stdbool.h>
#include <stdint.h>

#include "native_actor_class.h"

enum FcActorHandler {
    FC_ACTOR_NONE, FC_ACTOR_PLAYER, FC_ACTOR_ANIMATED, FC_ACTOR_AIMING,
    FC_ACTOR_FLIGHT, FC_ACTOR_MOVING_SUPPORT, FC_ACTOR_LINKED_MODEL,
    FC_ACTOR_FIXED_SUPPORT, FC_ACTOR_CLASS_13, FC_ACTOR_TRIGGER,
    FC_ACTOR_PICKUP, FC_ACTOR_CARRIER, FC_ACTOR_PLATFORM, FC_ACTOR_RIG,
    FC_ACTOR_FIELD, FC_ACTOR_SQUAD, FC_ACTOR_TELEPORT, FC_ACTOR_FORCE,
    FC_ACTOR_SUPPLY_PAD, FC_ACTOR_VIDEO, FC_ACTOR_MARKER, FC_ACTOR_STRATEGIST,
    FC_ACTOR_ACTIVATION_CENTER, FC_ACTOR_PLAYER_PROXY, FC_ACTOR_COMPOUND_PART
};

/* Example from Precinct Assault. Sky Captain has class 37, slot 24
   and handler FC_ACTOR_STRATEGIST. Slot 27 has no catalog callback.
   The caller exposes the slot even when several slots share a handler. */
unsigned fc_catalog_slot(uint32_t actor_class);
enum FcActorHandler fc_catalog_handler(uint32_t selector);

/* Method 10 decides whether the scheduler should test this pair for a
   collision. A hit can then deliver method 11 to both actors. Pickups
   and teleport switches normally return the eligibility byte directly. */
enum FcContactQuery { FC_NO_USE_QUERY, FC_QUERY_ACTOR, FC_QUERY_ACTOR_AND_PLAYERS };

/* Class 7 split shells and class 15 mines share the same method map.
   The handlers decide separately which pairs pass the query. Class 2
   uses its own shot method and filter. */
enum FcProjectileAction {
    FC_PROJECTILE_SIZE, FC_PROJECTILE_INIT, FC_PROJECTILE_TICK, FC_PROJECTILE_DEATH,
    FC_PROJECTILE_PACKET, FC_PROJECTILE_QUERY, FC_PROJECTILE_CONTACT,
    FC_PROJECTILE_IGNORE, FC_PROJECTILE_COMMON
};
enum FcProjectileAction fc_split_mine_action(uint32_t method);

/* These aiming components create a linked model with their own
   descriptor. The callback selects the model and the class selects
   the descriptor layout. Class 11 also uses this model on its own. */
static inline bool fc_component_builds_link(uint32_t actor_class) {
    return actor_class==FC_CLASS_TURRET || actor_class==33 || actor_class==FC_CLASS_CAPTURE;
}

/* Keep the selector order used by fc_guest_linked_model_method. */
enum FcLinkedModelAction {
    FC_LINK_SIZE, FC_LINK_INIT, FC_LINK_TICK, FC_LINK_PACKET,
    FC_LINK_PAIR_QUERY, FC_LINK_CONTACT, FC_LINK_IMPACT, FC_LINK_COMMON
};
enum FcLinkedModelAction fc_linked_model_action(uint32_t method);

/* Only packet, contact and impact methods reach this decision. The
   pair query runs on the model itself, even when it has a parent. */
enum FcLinkedHit { FC_LINK_COMMON_HIT, FC_LINK_IGNORE_PACKET, FC_LINK_CALL_PARENT };
static inline enum FcLinkedHit fc_linked_model_hit(enum FcLinkedModelAction action,bool attached) {
    if (!attached) return FC_LINK_COMMON_HIT;
    return action==FC_LINK_PACKET ? FC_LINK_IGNORE_PACKET : FC_LINK_CALL_PARENT;
}

/* A captain bypasses eligibility for a separate range test, even when
   the signed health of the pickup has reached zero. */
static inline bool fc_pickup_notifies_captain(int16_t pickup_health) {
    return pickup_health>=0;
}

/* Pads can try their own contact test during method 10. Its outcome is
   independent of the result sent back to the pair scheduler. */
enum FcContactQuery fc_pad_query(uint8_t mode);
typedef struct { bool try_grant; uint32_t pair_result; } FcPadResult;
FcPadResult fc_pad_result(uint32_t eligibility);

/* A trigger uses the same bit to request the player check and to
   suppress repeats. A callback can change the bit between those tests. */
enum { FC_TRIGGER_ONCE_PER_TICK=4, FC_TRIGGER_DISABLED=16 };
enum FcContactQuery fc_trigger_query(uint8_t flags);
uint32_t fc_trigger_same_tick(uint32_t response,uint8_t current_flags);

/* The same command has separate meanings on a player, its visual
   proxy, and the parts of a carrier or squad. */
enum FcPilotAction {
    FC_PILOT_SIZE, FC_PILOT_INIT, FC_PILOT_DIFFERENT, FC_PILOT_TICK, FC_PILOT_DEATH,
    FC_PILOT_RELEASE, FC_PILOT_HIT, FC_PILOT_EMPTY, FC_PILOT_CONTACT, FC_PILOT_COMMON
};
enum FcBodyAction {
    FC_BODY_SIZE, FC_BODY_INIT, FC_BODY_DIFFERENT, FC_BODY_DRAW, FC_BODY_CONTACT,
    FC_BODY_STOP, FC_BODY_EMPTY, FC_BODY_COMMON
};
enum FcPartAction {
    FC_PART_SIZE, FC_PART_INIT, FC_PART_DIFFERENT, FC_PART_DAMAGE,
    FC_PART_RELEASE, FC_PART_AFTER_UNLINK, FC_PART_COMMON, FC_PART_CONTACT,
    FC_PART_EMPTY
};
typedef struct {
    enum FcPilotAction player;
    enum FcBodyAction proxy;
    enum FcPartAction part;
} FcLinkedMethods;

FcLinkedMethods fc_linked_methods(uint32_t method);

/* A detached part handles damage independently. Method 5 still attempts
   unlink. Sample the flag afterwards, even if no slot was found.
   Marking the owner sets negative health for a later active pass. */
enum FcPartResponse {
    FC_PART_LOCAL, FC_PART_IGNORE, FC_PART_FORWARD, FC_PART_MARK_OWNER_DYING
};
enum { FC_PART_DETACHED=1 };
static inline bool fc_part_attached(uint8_t flags) {
    return !(flags&FC_PART_DETACHED);
}

/* The span includes holes. Both the squad's own loops and a part
   searching for its slot stop immediately on a nonpositive count. */
static inline bool fc_squad_in_span(int32_t index,int8_t span) {
    return index<span;
}

enum FcPartResponse fc_part_response(enum FcPartAction action,uint8_t flags);
enum FcActorHandler fc_part_owner(uint8_t owner_class);

/* After the common damage callback, a positive result marks the proxy
   and goes through player damage. Only the health add-back is narrowed. */
typedef struct {
    uint32_t amount, proxy_mark;
} FcPlayerPacket;

FcPlayerPacket fc_pilot_damage_packet(int32_t result);
uint16_t fc_pilot_undo_common_damage(uint16_t current,FcPlayerPacket packet);

/* Generic aircraft handler for command 4, before reading class or
   advancing the RNG. It forwards state 5 to common. The captain's own
   handler intercepts state 5 first to check the reset timer. */
enum FcFlightStop { FC_STOP_FORWARD, FC_STOP_KEEP_FALLING, FC_STOP_CHOOSE };
enum FcFlightStop fc_flight_stop(uint8_t movement);

enum {
    FC_STOP_ROLL_MASK=15, FC_STOP_SCATTER_COUNT=10,
    FC_FLIGHT_BANK_MASK=4095, FC_FLIGHT_BANK_CENTER=2048
};
/* Class 37 scatters without a draw. Only a failed roll rechecks class. */
static inline bool fc_flight_stop_scatters(uint8_t actor_class,uint32_t draw) {
    return actor_class==FC_CLASS_CAPTAIN || (draw&FC_STOP_ROLL_MASK)<FC_STOP_SCATTER_COUNT;
}
static inline uint32_t fc_flight_bank_kick(uint32_t draw) {
    return (draw&FC_FLIGHT_BANK_MASK)-FC_FLIGHT_BANK_CENTER;
}

bool fc_captain_reset_due(uint16_t remaining);

#endif
