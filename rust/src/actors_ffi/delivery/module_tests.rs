//! The dispatch fixture observes every destination without linking a world.
//! Other fixtures can link one real receiver at a time by its C entry point.
use super::Call;

pub(super) type Context<'a> = ();

#[unsafe(no_mangle)]
extern "C" fn fc_check_delivery(target: u32, message: Call) -> u32 {
    super::dispatch((), target, message)
}

// Keep each recorder and the corresponding real receiver paired. Only
// the three projectile handlers also receive the installed handler word.
macro_rules! receivers {
    ($module:ident { $($method:ident $(($target:ident))? => $entry:ident),+ $(,)? }) => {
        pub(super) mod $module {
            use super::Call;
            $(
                pub(in crate::actors_ffi::delivery) fn $method(
                    _: (), $($target: u32,)? message: Call,
                ) -> u32 {
                    unsafe extern "C" {
                        #[link_name = concat!("record_", stringify!($entry))]
                        fn record($($target: u32,)? message: Call) -> u32;
                    }
                    // SAFETY: the recorder inspects the borrowed message synchronously.
                    unsafe { record($($target,)? message) }
                }

                #[unsafe(no_mangle)]
                extern "C" fn $entry($($target: u32,)? message: Call) -> u32 {
                    // SAFETY: the fixture supplies the live directory and matching
                    // payload through the entire call, including nested deliveries.
                    unsafe {
                        crate::records::enter(|r| {
                            crate::actors_ffi::$module::$method(r, $($target,)? message)
                        })
                    }
                }
            )+
        }
    };
}

receivers!(aircraft {
    flight => fc_aircraft_method,
    captain => fc_sky_captain_method,
});
receivers!(component { handle => fc_aiming_component_method });
receivers!(deploy { handle => fc_deployable_actor_method });
receivers!(force {
    field => fc_force_field_method,
    center => fc_activation_center_method,
});
receivers!(fragments { handle => fc_model_breakup_method });
receivers!(interactions {
    class_13 => fc_class_13_method,
    trigger => fc_contact_trigger_method,
    teleport => fc_teleport_method,
    video => fc_video_surface_method,
    marker => fc_map_marker_method,
});
receivers!(parts {
    linked => fc_linked_model_method,
    carrier => fc_single_part_owner_method,
    squad => fc_multi_part_owner_method,
    child => fc_compound_part_method,
    remains => fc_remains_method,
});
receivers!(patrol { handle => fc_patrol_actor_method });
receivers!(pickups {
    loose => fc_pickup_method,
    supply => fc_supply_pad_method,
});
receivers!(pilots {
    mech => fc_player_mech_method,
    proxy => fc_player_proxy_method,
    lost_player => fc_lost_player_method,
    lost_proxy => fc_lost_proxy_method,
});
receivers!(platforms {
    lift => fc_moving_support_method,
    fixed => fc_fixed_support_method,
    moving => fc_moving_platform_method,
});
receivers!(projectile { handle(target) => fc_projectile_method });
receivers!(vehicle { handle => fc_animated_actor_method });
