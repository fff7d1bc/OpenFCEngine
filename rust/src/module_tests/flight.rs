//! Isolated caller fixtures can inspect the stages of a flight tick.
//! Copy the registration before invoking a callback so it can re-enter.
use crate::{
    actors::Actor,
    actors_ffi::aircraft::Sky,
    flight::{Aircraft, Airspace},
    geometry::Vec3,
    mission::State,
    records::enter,
    targeting::search::Query,
};
use core::{ffi::c_void, ptr};

type Phase = extern "C" fn(u32, i32);
type Vector = extern "C" fn(u32, *const Vec3, *const Vec3, i32);
type Service = extern "C" fn(u32, u32, u32, u32, u32) -> u8;
type Impact = extern "C" fn(u8, u32, *const c_void, u16, u32);

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct Hooks {
    pub draw: Option<extern "C" fn() -> u32>,
    pub find: Option<extern "C" fn(u32, Query) -> u32>,
    pub height: Option<extern "C" fn(u32) -> u32>,
    pub arm: Option<extern "C" fn(u32, u32)>,
    pub service: Option<Service>,
    pub retire: Option<extern "C" fn(u32)>,
    pub impact: Option<Impact>,
    home: Option<Phase>,
    decision: Option<Phase>,
    step: Option<extern "C" fn(u32, u32)>,
    command: Option<Vector>,
    up: Option<extern "C" fn(u32, *const Vec3)>,
    initial_goal: Option<extern "C" fn(u32)>,
}

static CALLBACKS: State<Option<Hooks>> = State::new(None);

#[unsafe(no_mangle)]
extern "C" fn fc_test_flight(input: *const Hooks) {
    // SAFETY: the fixture supplies this table through registration only.
    let hooks = unsafe { input.as_ref() }.copied();
    CALLBACKS.try_with(|current| *current = hooks).unwrap();
}

pub fn hooks() -> Hooks {
    CALLBACKS
        .try_with(|current| *current)
        .unwrap()
        .unwrap_or_default()
}

pub fn home(actor: Actor, complete: bool) {
    if let Some(callback) = hooks().home {
        callback(actor.key(), complete.into());
    }
}

pub fn decision(actor: Actor, complete: bool) {
    if let Some(callback) = hooks().decision {
        callback(actor.key(), complete.into());
    }
}

pub fn step(actor: Actor, elapsed: u32) {
    if let Some(callback) = hooks().step {
        callback(actor.key(), elapsed);
    }
}

pub fn command(actor: Actor, target: Option<&Vec3>, request: &Vec3) {
    if let Some(callback) = hooks().command {
        callback(
            actor.key(),
            target.map_or(ptr::null(), ptr::from_ref),
            request,
            target.is_none().into(),
        );
    }
}

pub fn up(actor: Actor, point: &Vec3) {
    if let Some(callback) = hooks().up {
        callback(actor.key(), point);
    }
}

pub fn initial_goal(actor: Actor) {
    if let Some(callback) = hooks().initial_goal {
        callback(actor.key());
    }
}

fn with_plane(key: u32, call: impl FnOnce(Aircraft<'_>)) {
    let actor = Actor::at(key).expect("fixture aircraft");
    // SAFETY: the fixture owns the actor and every linked table until return.
    unsafe { enter(|r| call(Aircraft { r, actor })) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_choose_captain_orders(key: u32) {
    with_plane(key, |plane| plane.decide(|| Sky(plane.r).draw()))
}

#[unsafe(no_mangle)]
extern "C" fn fc_update_aircraft(key: u32, elapsed: u32) {
    with_plane(key, |plane| plane.update(&Sky(plane.r), elapsed))
}

#[unsafe(no_mangle)]
extern "C" fn fc_update_captain(key: u32, elapsed: u32) {
    with_plane(key, |plane| plane.update_captain(&Sky(plane.r), elapsed))
}
