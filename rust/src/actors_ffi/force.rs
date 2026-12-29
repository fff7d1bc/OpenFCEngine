//! Class 31 borrows a descriptor during setup and the broadcast's
//! horizontal limits during a tick. Neither outlives the incoming call.
use super::{Actor, Call, Events, Host, Limits, Records, enter};
use crate::{
    actors::{force, messages::Method},
    terrain_ffi,
};

use super::routes;
fn initialize(r: Records<'_>, message: Call) {
    let actor = Actor::at(message.actor).expect("force field");
    force::initialize(
        r,
        actor,
        message.definition(r),
        || r.u32(message.references(r) + 24),
        |point| terrain_ffi::ranked(r, point, -1),
        |config, route, graph| routes::start(r, config, route, graph, actor),
    );
}

pub(super) fn tick(r: Records<'_>, actor: Actor, elapsed: u32, limits: Limits) {
    force::tick(
        r,
        actor,
        elapsed,
        limits,
        |handle| Events::stop(&mut Host, handle),
        |route| routes::update(r, route, elapsed, actor) != 0,
    );
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) unsafe extern "C" fn fc_force_field_method(message: Call) -> u32 {
    // SAFETY: the dispatcher keeps the typed payload alive for the
    // duration of the specified method, on the simulation thread.
    unsafe {
        enter(|r| {
            match message.kind() {
                Method::Size => return force::SIZE,
                Method::Init => {
                    message.common(r);
                    initialize(r, message);
                }
                Method::Tick => {
                    let actor = Actor::at(message.actor).expect("force field");
                    let limits = message
                        .limits()
                        .map_or_else(Limits::default, |pass| pass.get());
                    tick(r, actor, message.argument, limits);
                }
                _ => return message.common(r),
            }
            0
        })
    }
}

// The activation center and force field share the same route service.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_activation_center_method(message: Call) -> u32 {
    use crate::actors::center;
    let actor = || Actor::at(message.actor).expect("activation center");
    // SAFETY: the live setup keys and route belong to this synchronous
    // actor method. No borrowed data is held across a route callback.
    unsafe {
        enter(|r| {
            match message.kind() {
                Method::Size => return 288,
                Method::Init => {
                    message.common(r);
                    center::initialize(r, actor(), message.definition(r), |config, route| {
                        let graph = r.u32(message.references(r) + 24);
                        routes::start(r, config, route, graph, actor());
                    });
                }
                Method::Tick => center::tick(r, actor(), |route| {
                    routes::update(r, route, message.argument, actor()) != 0
                }),
                Method::Release => {
                    center::release(r, actor());
                    return message.common(r);
                }
                Method::Draw
                | Method::Death
                | Method::Query
                | Method::Contact
                | Method::Nearest
                | Method::Impact => {}
                _ => return message.common(r),
            }
            0
        })
    }
}
