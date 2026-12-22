#ifndef FC_ACTOR_CATALOG_H
#define FC_ACTOR_CATALOG_H
#include "actor_class.h"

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

#endif
