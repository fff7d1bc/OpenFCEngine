//! Death effects can change the remains record before retirement.
use super::{Actor, Records};
use crate::actors::fields;
#[cfg(feature = "module-tests")]
use crate::module_tests::storage::impact;
#[cfg(not(feature = "module-tests"))]
use crate::weapons_ffi::impact;
use core::ptr;

#[cfg(not(feature = "module-tests"))]
use super::retire;
#[cfg(not(feature = "module-tests"))]
use crate::actors::by_id;

#[cfg(not(feature = "module-tests"))]
fn remains(r: Records<'_>, actor: Actor) {
    crate::actors::factory::create_remains(r, &super::Host, actor);
}
#[cfg(feature = "module-tests")]
use crate::module_tests::storage::{by_id, remains, retire};

fn publish(r: Records<'_>, actor: Actor, effects: bool) -> bool {
    let Some(death) = actor.begin_death(r) else {
        return false;
    };
    let source = death.source.and_then(|id| by_id(r, id));
    let selector = actor.bands(r);
    if effects && selector != 0 {
        let placement = source.and_then(|shot| shot.death_placement(r));
        let mask = u16::from((actor.damage_kind(r) >> 3) & 0x1e);
        let overrides = placement
            .as_ref()
            .map_or(ptr::null(), |p| p.as_ptr().cast());
        // SAFETY: emit consumes the placement during this synchronous call.
        unsafe {
            impact::emit(r, actor, selector, overrides, mask, 2);
        }
    }
    if r.u32(actor.key() + fields::REMAINS) != 0 {
        remains(r, actor);
    }
    true
}

fn destroy(r: Records<'_>, actor: Actor) -> u32 {
    if !publish(r, actor, true) {
        return 0;
    }
    retire(r, actor);
    1
}

// A player can eject or recover after the death notification. Its
// identity remains in the roster for the caller's ownership check.
#[cfg(not(feature = "module-tests"))]
pub(crate) fn player(r: Records<'_>, actor: Actor, effects: bool) -> bool {
    publish(r, actor, effects)
}

#[cfg(not(feature = "module-tests"))]
pub(super) fn end(r: Records<'_>, key: u32) -> u32 {
    destroy(r, Actor::at(key).expect("live actor"))
}
#[cfg(feature = "module-tests")]
pub(crate) use crate::module_tests::storage::{end, player};

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_end_actor(key: u32) -> u32 {
    // SAFETY: the impact fixture owns the records and the full notification.
    unsafe { crate::records::enter(|r| destroy(r, Actor::at(key).expect("live actor"))) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_player_loss(key: u32, effects: bool) -> bool {
    // SAFETY: the fixture owns the player and observes each synchronous step.
    unsafe { crate::records::enter(|r| publish(r, Actor::at(key).expect("live player"), effects)) }
}
