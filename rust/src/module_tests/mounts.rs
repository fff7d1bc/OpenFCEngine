//! Standalone checks can exercise the same two operations as a player turn.
use crate::{actors::Actor, contacts::Shape, mounts, records::enter};

#[unsafe(no_mangle)]
pub extern "C" fn fc_refresh_model_center(model: u32) {
    // SAFETY: the fixture supplies a live instance and frame table.
    unsafe { enter(|r| Shape::at(model).refresh_center(r)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn fc_update_player_mounts(proxy: u32, elapsed: u32) {
    let proxy = Actor::at(proxy).expect("mount proxy");
    // SAFETY: the fixture owns all player records for this call.
    unsafe { enter(|r| mounts::update(r, proxy, elapsed)) }
}

mod probes {
    use super::*;
    use crate::mission::State;

    type Observe = extern "C" fn(u32, u32);
    static HOOKS: State<(Option<Observe>, Option<Observe>)> = State::new((None, None));

    #[unsafe(no_mangle)]
    extern "C" fn fc_trace_mounts(replace: Option<Observe>, socket: Option<Observe>) {
        HOOKS.try_with(|hooks| *hooks = (replace, socket)).unwrap();
    }
    pub fn observe_mounts(proxy: Actor, elapsed: u32) -> bool {
        if let Some(callback) = HOOKS.try_with(|hooks| hooks.0).unwrap() {
            callback(proxy.key(), elapsed);
            true
        } else {
            false
        }
    }
    pub fn observe_socket(model: Shape, slot: u32) {
        if let Some(callback) = HOOKS.try_with(|hooks| hooks.1).unwrap() {
            callback(model.key(), slot);
        }
    }
}
pub use probes::{observe_mounts, observe_socket};
