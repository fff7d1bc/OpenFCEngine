//! Run one real view loop with independent observers for the actor stages.
use crate::{
    actors_ffi::{
        Host,
        tick::{self, Stages},
    },
    clock_ffi::{self, Timeline},
    exclusive::State,
    records::{Records, enter},
};

unsafe extern "C" {
    fn fc_update_regions(delta: u32);
    fn fc_tick_effects(delta: u32);
    fn fc_service_spawns(delta: u32);
}

pub(crate) fn update_regions(_: Records<'_>, delta: u32, _: &Host) {
    // SAFETY: the fixture observes the elapsed time synchronously by value.
    unsafe { fc_update_regions(delta) }
}

pub(crate) fn advance_effects(_: Records<'_>, delta: u32) {
    // SAFETY: no record pointer crosses the call to the effects observer.
    unsafe { fc_tick_effects(delta) }
}

pub(crate) fn service_spawns(_: Records<'_>, delta: u32) {
    // SAFETY: the fixture owns the spawn table until the whole tick returns.
    unsafe { fc_service_spawns(delta) }
}

// These standalone callers supply single ticks outside a mission visit.
// Preserve a held map across calls without keeping the gate across observers.
fn advance(r: Records<'_>, stages: &impl Stages) {
    static TIME: State<Option<Timeline>> = State::new(Some(Timeline::detached(clock_ffi::Host)));
    let mut time = TIME
        .try_with(Option::take)
        .flatten()
        .expect("overlapping fixture ticks");
    tick::advance(r, stages, &mut time);
    TIME.try_with(|slot| *slot = Some(time))
        .expect("fixture clock publication");
}

#[unsafe(no_mangle)]
extern "C" fn fc_run_world_tick() {
    // SAFETY: the caller keeps the world mapped for the entire tick.
    unsafe { enter(|r| advance(r, &Host)) }
}

type Step = extern "C" fn();
struct Probe {
    begin: extern "C" fn(u32),
    health: Step,
    nearest: Step,
    finish: Step,
}
impl Stages for Probe {
    fn begin(&self, _: Records<'_>, split: bool) {
        (self.begin)(split.into());
    }
    fn health(&self, _: Records<'_>) {
        (self.health)();
    }
    fn nearest(&self, _: Records<'_>) {
        (self.nearest)();
    }
    fn finish(&self, _: Records<'_>) {
        (self.finish)();
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_world_tick(
    begin: extern "C" fn(u32),
    health: Step,
    nearest: Step,
    finish: Step,
) {
    // SAFETY: all observers complete before the fixture unmaps the records.
    unsafe {
        enter(|r| {
            advance(
                r,
                &Probe {
                    begin,
                    health,
                    nearest,
                    finish,
                },
            )
        })
    }
}
