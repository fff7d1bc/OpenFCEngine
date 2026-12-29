#ifndef FC_ACTOR_CATALOG_H
#define FC_ACTOR_CATALOG_H
#include "actor_class.h"

/* Handler identities are local to the running game. A class, its
   catalog slot and the handler selected for an instance are separate.
   Compound parts and the two campaign-loss handlers can be installed
   without looking up an authored class. P selects the projectile method,
   which receives the installed handler alongside the usual message. */
#define FC_ACTOR_HANDLERS(X,P) \
    X(FC_ACTOR_PLAYER,fc_player_mech_method) \
    X(FC_ACTOR_ANIMATED,fc_animated_actor_method) \
    X(FC_ACTOR_AIMING,fc_aiming_component_method) \
    X(FC_ACTOR_FLIGHT,fc_aircraft_method) \
    X(FC_ACTOR_MOVING_SUPPORT,fc_moving_support_method) \
    X(FC_ACTOR_LINKED_MODEL,fc_linked_model_method) \
    X(FC_ACTOR_FIXED_SUPPORT,fc_fixed_support_method) \
    X(FC_ACTOR_CLASS_13,fc_class_13_method) \
    X(FC_ACTOR_TRIGGER,fc_contact_trigger_method) \
    X(FC_ACTOR_PICKUP,fc_pickup_method) \
    X(FC_ACTOR_CARRIER,fc_single_part_owner_method) \
    X(FC_ACTOR_PLATFORM,fc_moving_platform_method) \
    X(FC_ACTOR_RIG,fc_patrol_actor_method) \
    X(FC_ACTOR_FIELD,fc_deployable_actor_method) \
    X(FC_ACTOR_SQUAD,fc_multi_part_owner_method) \
    X(FC_ACTOR_TELEPORT,fc_teleport_method) \
    X(FC_ACTOR_FORCE,fc_force_field_method) \
    X(FC_ACTOR_SUPPLY_PAD,fc_supply_pad_method) \
    X(FC_ACTOR_VIDEO,fc_video_surface_method) \
    X(FC_ACTOR_MARKER,fc_map_marker_method) \
    X(FC_ACTOR_STRATEGIST,fc_sky_captain_method) \
    X(FC_ACTOR_ACTIVATION_CENTER,fc_activation_center_method) \
    X(FC_ACTOR_PLAYER_PROXY,fc_player_proxy_method) \
    X(FC_ACTOR_COMPOUND_PART,fc_compound_part_method) \
    P(FC_ACTOR_SHOT,fc_projectile_method) \
    X(FC_ACTOR_BREAKUP,fc_model_breakup_method) \
    P(FC_ACTOR_SPLIT,fc_projectile_method) \
    P(FC_ACTOR_MINE,fc_projectile_method) \
    X(FC_ACTOR_REMAINS,fc_remains_method) \
    X(FC_ACTOR_LOST_PLAYER,fc_lost_player_method) \
    X(FC_ACTOR_LOST_PROXY,fc_lost_proxy_method)

enum FcActorHandler {
    FC_ACTOR_NONE,
#define FC_HANDLER_ID(kind,function) kind,
    FC_ACTOR_HANDLERS(FC_HANDLER_ID,FC_HANDLER_ID)
#undef FC_HANDLER_ID
};

/* Standalone actor index and catalog checks. Sky Captain has class
   37, slot 24 and handler FC_ACTOR_STRATEGIST. Slot 27 is empty. */
unsigned fc_catalog_slot(uint32_t actor_class);
enum FcActorHandler fc_catalog_handler(uint32_t selector);

#endif
