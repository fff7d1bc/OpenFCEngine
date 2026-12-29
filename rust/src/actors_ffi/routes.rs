//! Route services stay on the simulation thread. A vehicle's reversal
//! refreshes its pose immediately, before changing traffic and history.
use super::{Actor, Host, Records, vehicle};
#[cfg(feature = "module-tests")]
use crate::module_tests::routes::hooks;
use crate::{
    actors::{
        vehicle::route::{Route, Services},
        wreckage,
    },
    geometry::Vec3,
    random,
    targeting::search,
    terrain_ffi,
};

impl Services for Host {
    fn draw(&self) -> u32 {
        #[cfg(feature = "module-tests")]
        if let Some(draw) = hooks().draw {
            return draw();
        }
        random::primary()
    }
    fn find(&self, r: Records<'_>, actor: Actor, query: search::Query) -> Option<Actor> {
        #[cfg(feature = "module-tests")]
        if let Some(find) = hooks().find {
            return Actor::at(find(actor.key(), query));
        }
        search::find(r, actor, query, random::primary, |from, to| {
            terrain_ffi::surface(r, from, to, false) != 0
        })
    }
    fn retire(&self, r: Records<'_>, actor: Actor) {
        #[cfg(feature = "module-tests")]
        if let Some(retire) = hooks().retire {
            return retire(actor.key());
        }
        super::retire(r, actor)
    }
    fn pose(&self, r: Records<'_>, actor: Actor) {
        #[cfg(feature = "module-tests")]
        if let Some(pose) = hooks().pose {
            return pose(actor.key());
        }
        vehicle::pose(r, actor)
    }
    fn floor(&self, r: Records<'_>, point: Vec3) -> i32 {
        terrain_ffi::ranked(r, point, -1)
    }
    fn wreckage_motion(&self, amount: i32) {
        wreckage::CURRENT.motion(amount as u32)
    }
}

pub(super) fn start(r: Records<'_>, config: u32, route: u32, graph: u32, actor: Actor) {
    #[cfg(feature = "module-tests")]
    if let Some(start) = hooks().start {
        return start(config, route, graph, actor.key());
    }
    Route::new(r, route, actor).start(&Host, config, graph);
}
pub(super) fn update(r: Records<'_>, route: u32, elapsed: u32, actor: Actor) -> u32 {
    #[cfg(feature = "module-tests")]
    if let Some(update) = hooks().update {
        return update(route, elapsed, actor.key());
    }
    Route::new(r, route, actor).update(&Host, elapsed)
}
