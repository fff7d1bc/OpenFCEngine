//! Both views share one turn. Rendering a view is part of that turn,
//! since some effects draw from the gameplay random stream.
use super::{Host, SCHEDULER, active, select};
use crate::clock_ffi::Timeline;
use crate::mission::phase::{FROZEN, PAUSED};
use crate::schedule;
use crate::{
    actors::{self, DELTA},
    records::Records,
    tactical::Views,
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_update_regions(delta: u32);
    #[cfg(feature = "module-tests")]
    fn fc_tick_effects(delta: u32);
    #[cfg(feature = "module-tests")]
    fn fc_service_spawns(delta: u32);
}

pub(crate) trait Stages {
    fn begin(&self, r: Records<'_>, split: bool);
    fn health(&self, r: Records<'_>);
    fn nearest(&self, r: Records<'_>);
    fn finish(&self, r: Records<'_>);
}
impl Stages for Host {
    fn begin(&self, r: Records<'_>, split: bool) {
        schedule::advance_timers(r, r.u32(DELTA));
        select(r, split.into());
        actors::commands::process(r, &mut Host);
        active::broadcast(r, &mut Host, active::Event::tick(r.u32(DELTA)));
    }
    fn health(&self, r: Records<'_>) {
        active::health(r, &mut Host);
    }
    fn nearest(&self, r: Records<'_>) {
        active::notify_nearest(r, &mut Host);
    }
    fn finish(&self, r: Records<'_>) {
        // The script can reenter the scheduler. No borrow survives the call.
        schedule::run_rules(r, r.u32(DELTA), |program| {
            crate::scripts_ffi::run(r, program, 0, u32::MAX, 0)
        });
        SCHEDULER.sweep(r, &Host);
    }
}

fn cue(actor: u32) {
    crate::sound::event(62, actor)
}

fn resume(r: Records<'_>, time: &mut Timeline) {
    if r.u8(FROZEN) != 0 {
        time.resume_map(r);
        crate::sound::enable(1);
    }
    r.set_u8(FROZEN, 0);
}

fn hold(r: Records<'_>, views: Views, time: &mut Timeline) {
    if r.u8(FROZEN) == 0 {
        // Pause once, after submitting both views.
        time.pause();
        crate::sound::clear();
        cue(views.pause_owner(r));
    }
    r.set_u8(FROZEN, 1);
    r.set_u32(PAUSED, 1);
}

pub(crate) fn advance(r: Records<'_>, stages: &impl Stages, time: &mut Timeline) {
    let views = Views::sample(r, cue);
    // Each callback can replace the duration. Never carry it to the next
    // stage, even when both players are using the same view.
    if !views.hold {
        resume(r, time);
        stages.begin(r, views.split);
        // SAFETY: all three services operate synchronously on the live world.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_update_regions(r.u32(DELTA))
        }
        #[cfg(not(feature = "module-tests"))]
        crate::regions::update(r, r.u32(DELTA), &Host);
        stages.health(r);
        #[cfg(not(feature = "module-tests"))]
        crate::effects_ffi::tick::advance(r, r.u32(DELTA));
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_tick_effects(r.u32(DELTA))
        }
    }
    // The renderer collects contacts between view preparation and drawing.
    // While held it must reuse the last lists and skip all simulation work.
    crate::tactical::scene::present(r, &crate::render_ffi::Display, views);
    if views.hold {
        hold(r, views, time);
    } else {
        stages.nearest(r);
        // Spawn attempts see changes made even by the second camera.
        #[cfg(not(feature = "module-tests"))]
        super::service_spawns(r, r.u32(DELTA));
        // SAFETY: the tick fixture keeps its observer live for this turn.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_service_spawns(r.u32(DELTA))
        }
        stages.finish(r);
        r.set_u32(PAUSED, 0);
    }
}
