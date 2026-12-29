//! Optional observers for synthetic searches, failed allocations and area
//! callbacks. Unset fields keep the same services as a live game.
use super::launch::Moving;
use crate::{
    actors::Actor,
    mission::State,
    targeting::search::Query,
    weapons::launch::{Flight, Projectile},
};
use core::ffi::c_void;

type Launch = extern "C" fn(*const Moving) -> u32;
#[derive(Clone, Copy)]
#[repr(C)]
pub(crate) struct Hooks {
    pub allocate: Option<extern "C" fn(u32) -> u32>,
    pub retire: Option<extern "C" fn(u32)>,
    pub height: Option<extern "C" fn(u32) -> u32>,
    pub impact: Option<extern "C" fn(u8, u32, *const c_void, u16, u32)>,
    pub find: Option<extern "C" fn(u32, Query) -> u32>,
    pub nearest: Option<extern "C" fn(u32, u32, u32, u32) -> u32>,
    pub launch: Option<Launch>,
    pub area: Option<extern "C" fn(u32, u32, u32, u32)>,
}

static CALLBACKS: State<Hooks> = State::new(Hooks {
    allocate: None,
    retire: None,
    height: None,
    impact: None,
    find: None,
    nearest: None,
    launch: None,
    area: None,
});

#[unsafe(no_mangle)]
extern "C" fn fc_test_projectile_events(callbacks: Hooks) {
    CALLBACKS.try_with(|h| *h = callbacks).unwrap();
}

pub(crate) fn hooks() -> Hooks {
    CALLBACKS.try_with(|h| *h).unwrap()
}

pub(crate) fn companion(launch: Launch, p: Projectile) -> Option<Actor> {
    let Flight::Guided(shot) = p.flight else {
        unreachable!()
    };
    Actor::at(launch(&Moving {
        spec: p.spec,
        model: p.model,
        source: p.source.key,
        target: shot.target,
        flags: p.source.flags,
        options: shot.options,
        position: &p.origin,
        direction: &shot.direction,
        operand: shot.operand,
        subtype: shot.subtype,
        selector: shot.selector,
        effect: shot.effect,
    }))
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_split_explosion(key: u32, extra: u32) {
    crate::actors_ffi::projectile::test_split(key, extra);
}
