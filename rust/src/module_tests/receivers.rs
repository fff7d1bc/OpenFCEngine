//! These destinations live only in the C dispatch fixture. The rest of the
//! module tests can link one real actor at a time without its whole world.
use crate::actors_ffi::Call;

unsafe extern "C" {
    #[link_name = "record_fc_activation_center_method"]
    pub(crate) fn fc_activation_center_method(message: Call) -> u32;
    #[link_name = "record_fc_aiming_component_method"]
    pub(crate) fn fc_aiming_component_method(message: Call) -> u32;
    #[link_name = "record_fc_aircraft_method"]
    pub(crate) fn fc_aircraft_method(message: Call) -> u32;
    #[link_name = "record_fc_animated_actor_method"]
    pub(crate) fn fc_animated_actor_method(message: Call) -> u32;
    #[link_name = "record_fc_class_13_method"]
    pub(crate) fn fc_class_13_method(message: Call) -> u32;
    #[link_name = "record_fc_compound_part_method"]
    pub(crate) fn fc_compound_part_method(message: Call) -> u32;
    #[link_name = "record_fc_contact_trigger_method"]
    pub(crate) fn fc_contact_trigger_method(message: Call) -> u32;
    #[link_name = "record_fc_deployable_actor_method"]
    pub(crate) fn fc_deployable_actor_method(message: Call) -> u32;
    #[link_name = "record_fc_fixed_support_method"]
    pub(crate) fn fc_fixed_support_method(message: Call) -> u32;
    #[link_name = "record_fc_force_field_method"]
    pub(crate) fn fc_force_field_method(message: Call) -> u32;
    #[link_name = "record_fc_linked_model_method"]
    pub(crate) fn fc_linked_model_method(message: Call) -> u32;
    #[link_name = "record_fc_lost_player_method"]
    pub(crate) fn fc_lost_player_method(message: Call) -> u32;
    #[link_name = "record_fc_lost_proxy_method"]
    pub(crate) fn fc_lost_proxy_method(message: Call) -> u32;
    #[link_name = "record_fc_map_marker_method"]
    pub(crate) fn fc_map_marker_method(message: Call) -> u32;
    #[link_name = "record_fc_model_breakup_method"]
    pub(crate) fn fc_model_breakup_method(message: Call) -> u32;
    #[link_name = "record_fc_moving_platform_method"]
    pub(crate) fn fc_moving_platform_method(message: Call) -> u32;
    #[link_name = "record_fc_moving_support_method"]
    pub(crate) fn fc_moving_support_method(message: Call) -> u32;
    #[link_name = "record_fc_multi_part_owner_method"]
    pub(crate) fn fc_multi_part_owner_method(message: Call) -> u32;
    #[link_name = "record_fc_patrol_actor_method"]
    pub(crate) fn fc_patrol_actor_method(message: Call) -> u32;
    #[link_name = "record_fc_pickup_method"]
    pub(crate) fn fc_pickup_method(message: Call) -> u32;
    #[link_name = "record_fc_player_mech_method"]
    pub(crate) fn fc_player_mech_method(message: Call) -> u32;
    #[link_name = "record_fc_player_proxy_method"]
    pub(crate) fn fc_player_proxy_method(message: Call) -> u32;
    #[link_name = "record_fc_projectile_method"]
    pub(crate) fn fc_projectile_method(target: u32, message: Call) -> u32;
    #[link_name = "record_fc_remains_method"]
    pub(crate) fn fc_remains_method(message: Call) -> u32;
    #[link_name = "record_fc_single_part_owner_method"]
    pub(crate) fn fc_single_part_owner_method(message: Call) -> u32;
    #[link_name = "record_fc_sky_captain_method"]
    pub(crate) fn fc_sky_captain_method(message: Call) -> u32;
    #[link_name = "record_fc_supply_pad_method"]
    pub(crate) fn fc_supply_pad_method(message: Call) -> u32;
    #[link_name = "record_fc_teleport_method"]
    pub(crate) fn fc_teleport_method(message: Call) -> u32;
    #[link_name = "record_fc_video_surface_method"]
    pub(crate) fn fc_video_surface_method(message: Call) -> u32;
}
