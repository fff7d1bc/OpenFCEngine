//! Caller tests can substitute the entire route service. Junction tests
//! keep the real planner and observe the order of searches and draws.
use crate::{
    actors::{Actor, vehicle::route::Route},
    actors_ffi::Host,
    mission::State,
    records::enter,
    targeting::search::Query,
};

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub(crate) struct Hooks {
    pub start: Option<extern "C" fn(u32, u32, u32, u32)>,
    pub update: Option<extern "C" fn(u32, u32, u32) -> u32>,
    pub draw: Option<extern "C" fn() -> u32>,
    pub find: Option<extern "C" fn(u32, Query) -> u32>,
    pub retire: Option<extern "C" fn(u32)>,
    pub pose: Option<extern "C" fn(u32)>,
    pub plan: Option<extern "C" fn(i32)>,
    pub pick: Option<extern "C" fn(u32, u32, u32, i32)>,
    pub corner: Option<extern "C" fn(u32, u32)>,
    pub ballot: Option<extern "C" fn(u32, u32)>,
    pub scores: Option<extern "C" fn(*const i32)>,
}
static CALLBACKS: State<Option<Hooks>> = State::new(None);
#[unsafe(no_mangle)]
extern "C" fn fc_test_routes(callbacks: Hooks) {
    CALLBACKS.try_with(|h| *h = Some(callbacks)).unwrap();
}
pub(crate) fn hooks() -> Hooks {
    CALLBACKS.try_with(|h| *h).unwrap().unwrap_or_default()
}

fn run<T>(route: u32, actor: u32, body: impl FnOnce(Route<'_>) -> T) -> T {
    // SAFETY: the fixture maps its graph and vehicle for this call.
    unsafe { enter(|r| body(Route::new(r, route, Actor::at(actor).expect("route actor")))) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_start_route(config: u32, route: u32, entry: u32, actor: u32) {
    run(route, actor, |route| route.start(&Host, config, entry));
}
#[unsafe(no_mangle)]
extern "C" fn fc_update_route(route: u32, elapsed: u32, actor: u32) -> u32 {
    run(route, actor, |route| route.update(&Host, elapsed))
}
#[unsafe(no_mangle)]
extern "C" fn fc_plan_route_segment(route: u32, actor: u32, approaching: i32) {
    run(route, actor, |route| route.plan(&Host, approaching != 0));
}
#[unsafe(no_mangle)]
extern "C" fn fc_sample_route_corner(route: u32, distance: i32, actor: u32) {
    run(route, actor, |route| route.sample(distance));
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_route_exit(route: u32, actor: u32, junction: i32) -> i32 {
    run(route, actor, |route| route.choose(&Host, junction))
}
