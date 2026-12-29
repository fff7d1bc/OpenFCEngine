//! Select a receiver by the installed handler. A message can replace that
//! handler before the reply, so a class lookup here would be incorrect.
use super::Call;
use crate::actors::handler;

#[cfg(not(feature = "module-tests"))]
use super::{
    aircraft::{fc_aircraft_method, fc_sky_captain_method},
    component::fc_aiming_component_method,
    deploy::fc_deployable_actor_method,
    force::{fc_activation_center_method, fc_force_field_method},
    fragments::fc_model_breakup_method,
    interactions::{
        fc_class_13_method, fc_contact_trigger_method, fc_map_marker_method, fc_teleport_method,
        fc_video_surface_method,
    },
    parts::{
        fc_compound_part_method, fc_linked_model_method, fc_multi_part_owner_method,
        fc_remains_method, fc_single_part_owner_method,
    },
    patrol::fc_patrol_actor_method,
    pickups::{fc_pickup_method, fc_supply_pad_method},
    pilots::{
        fc_lost_player_method, fc_lost_proxy_method, fc_player_mech_method, fc_player_proxy_method,
    },
    platforms::{fc_fixed_support_method, fc_moving_platform_method, fc_moving_support_method},
    projectile::fc_projectile_method,
    vehicle::fc_animated_actor_method,
};
#[cfg(feature = "module-tests")]
use crate::module_tests::receivers::*;

// The standalone test calls this same match with a recording endpoint
// at each destination. It also checks replies nested inside a dispatch.
#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_check_delivery"))]
pub(super) extern "C" fn fc_actor_dispatch(target: u32, message: Call) -> u32 {
    // SAFETY: the caller keeps the handler-specific payload and setup
    // valid until this synchronous call, including nested messages, ends.
    unsafe {
        match target {
            handler::PLAYER => fc_player_mech_method(message),
            handler::ANIMATED => fc_animated_actor_method(message),
            handler::AIMING => fc_aiming_component_method(message),
            handler::FLIGHT => fc_aircraft_method(message),
            handler::MOVING_SUPPORT => fc_moving_support_method(message),
            handler::LINKED_MODEL => fc_linked_model_method(message),
            handler::FIXED_SUPPORT => fc_fixed_support_method(message),
            handler::CLASS_13 => fc_class_13_method(message),
            handler::TRIGGER => fc_contact_trigger_method(message),
            handler::PICKUP => fc_pickup_method(message),
            handler::CARRIER => fc_single_part_owner_method(message),
            handler::PLATFORM => fc_moving_platform_method(message),
            handler::RIG => fc_patrol_actor_method(message),
            handler::FIELD => fc_deployable_actor_method(message),
            handler::SQUAD => fc_multi_part_owner_method(message),
            handler::TELEPORT => fc_teleport_method(message),
            handler::FORCE => fc_force_field_method(message),
            handler::SUPPLY_PAD => fc_supply_pad_method(message),
            handler::VIDEO => fc_video_surface_method(message),
            handler::MARKER => fc_map_marker_method(message),
            handler::STRATEGIST => fc_sky_captain_method(message),
            handler::ACTIVATION_CENTER => fc_activation_center_method(message),
            handler::PLAYER_PROXY => fc_player_proxy_method(message),
            handler::COMPOUND_PART => fc_compound_part_method(message),
            handler::SHOT | handler::SPLIT | handler::MINE => fc_projectile_method(target, message),
            handler::BREAKUP => fc_model_breakup_method(message),
            handler::REMAINS => fc_remains_method(message),
            handler::LOST_PLAYER => fc_lost_player_method(message),
            handler::LOST_PROXY => fc_lost_proxy_method(message),
            _ => 0,
        }
    }
}
