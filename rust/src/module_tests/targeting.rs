//! C callers hold actor keys. Internal selection returns an actor or a miss.
use crate::actors::Actor;
use crate::records::enter;
use crate::targeting::search;
use crate::targeting::{self, Cone};
use crate::{random, terrain_ffi};

#[unsafe(no_mangle)]
pub extern "C" fn fc_find_target(source: u32, query: search::Query) -> u32 {
    let Some(actor) = Actor::at(source) else {
        return 0;
    };
    // SAFETY: this synchronous game-thread search owns its record reads.
    unsafe {
        enter(|r| {
            search::find(r, actor, query, random::primary, |start, end| {
                terrain_ffi::surface(r, start, end, false) != 0
            })
            .map_or(0, Actor::key)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn fc_target_distance(source: u32, target: u32, radius: u32, cutoff: u32) -> u32 {
    let (Some(source), Some(target)) = (Actor::at(source), Actor::at(target)) else {
        return u32::MAX;
    };
    // SAFETY: the source and target remain live for this range check.
    unsafe {
        enter(|r| {
            Cone::new(radius, cutoff)
                .distance(r, source, target)
                .map_or(u32::MAX, |d| d as u32)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn fc_nearest_target(source: u32, exclude: u32, radius: u32, cutoff: u32) -> u32 {
    let Some(actor) = Actor::at(source) else {
        return 0;
    };
    // SAFETY: the game thread owns the selected list during this scan.
    unsafe {
        enter(|r| {
            targeting::nearest(r, actor, Actor::at(exclude), Cone::new(radius, cutoff))
                .map_or(0, Actor::key)
        })
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn fc_acquire_target(actor: u32, automatic: u8) {
    let actor = Actor::at(actor).expect("missing player actor");
    // SAFETY: this turn owns the player's lock and exclusion.
    unsafe { enter(|r| targeting::acquire(r, actor, automatic != 0)) }
}

#[unsafe(no_mangle)]
pub extern "C" fn fc_tick_target(actor: u32, elapsed: u32) {
    let actor = Actor::at(actor).expect("missing player actor");
    // SAFETY: this turn owns the player's lock and weapon timers.
    unsafe { enter(|r| targeting::tick(r, actor, elapsed)) }
}
