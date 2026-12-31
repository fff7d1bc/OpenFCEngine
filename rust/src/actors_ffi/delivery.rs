//! Route a synchronous message by the installed handler. A callback can
//! replace it before the reply, so a class lookup here would be incorrect.
use super::Call;
use crate::actors::handler;

#[cfg(not(feature = "module-tests"))]
use super::{
    Records as Context, aircraft, component, deploy, force, fragments, interactions, parts, patrol,
    pickups, pilots, platforms, projectile, vehicle,
};
#[cfg(feature = "module-tests")]
mod module_tests;
#[cfg(feature = "module-tests")]
use module_tests::*;

/// The player passes its current record directory to every receiver.
/// The standalone dispatch check uses this same match with recording
/// endpoints that need no mission or actor storage.
pub(super) fn dispatch(r: Context<'_>, target: u32, message: Call) -> u32 {
    match target {
        handler::PLAYER => pilots::mech(r, message),
        handler::ANIMATED => vehicle::handle(r, message),
        handler::AIMING => component::handle(r, message),
        handler::FLIGHT => aircraft::flight(r, message),
        handler::MOVING_SUPPORT => platforms::lift(r, message),
        handler::LINKED_MODEL => parts::linked(r, message),
        handler::FIXED_SUPPORT => platforms::fixed(r, message),
        handler::CLASS_13 => interactions::class_13(r, message),
        handler::TRIGGER => interactions::trigger(r, message),
        handler::PICKUP => pickups::loose(r, message),
        handler::CARRIER => parts::carrier(r, message),
        handler::PLATFORM => platforms::moving(r, message),
        handler::RIG => patrol::handle(r, message),
        handler::FIELD => deploy::handle(r, message),
        handler::SQUAD => parts::squad(r, message),
        handler::TELEPORT => interactions::teleport(r, message),
        handler::FORCE => force::field(r, message),
        handler::SUPPLY_PAD => pickups::supply(r, message),
        handler::VIDEO => interactions::video(r, message),
        handler::MARKER => interactions::marker(r, message),
        handler::STRATEGIST => aircraft::captain(r, message),
        handler::ACTIVATION_CENTER => force::center(r, message),
        handler::PLAYER_PROXY => pilots::proxy(r, message),
        handler::COMPOUND_PART => parts::child(r, message),
        handler::SHOT | handler::SPLIT | handler::MINE => projectile::handle(r, target, message),
        handler::BREAKUP => fragments::handle(r, message),
        handler::REMAINS => parts::remains(r, message),
        handler::LOST_PLAYER => pilots::lost_player(r, message),
        handler::LOST_PROXY => pilots::lost_proxy(r, message),
        _ => 0,
    }
}
