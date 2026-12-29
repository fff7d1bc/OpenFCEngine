//! Open and close one local mission on the game thread. The same
//! allocation and release order applies to initial entry and retries.
pub(crate) mod flow;
use crate::{
    actors::{SCHEDULER, SESSION},
    actors_ffi, bindings,
    catalogue::descriptors,
    catalogue_ffi, clock_ffi,
    effects::strand,
    geometry,
    mission::level,
    pool::Route,
    pool_ffi::{self, storage},
    random,
    records::Records,
    scripts, terrain_ffi,
};
use core::ffi::c_char;

unsafe extern "C" {
    fn fc_player_fatal(format: *const c_char, ...) -> !;
}

pub(crate) fn allocate(bytes: u32) -> u32 {
    storage::allocate(bytes, Route::Low)
}

fn begin_level(r: Records<'_>) {
    level::begin(r, &SCHEDULER, allocate);
    terrain_ffi::level::begin(r);
}

fn entities(r: Records<'_>) {
    level::entities(r, allocate, |n, w| pool_ffi::create(n, w, Route::Low));
}

fn release_entities(r: Records<'_>) {
    level::release_entities(r, storage::release, terrain_ffi::level::end);
}

fn seed(value: u32) {
    // SAFETY: the recorder supplies the corresponding value on replay.
    random::seed(crate::lifecycle::seed(value));
}

// SAFETY for these host calls: the single game thread owns the mission
// and its devices. The archive is a key into the mapped path record.
// No roster, clock or pool is borrowed across an external operation.
fn begin(r: Records<'_>, archive: u32) -> clock_ffi::Timeline {
    level::prepare(r, archive);
    pool_ffi::reset();
    level::reset_slots(r, catalogue_ffi::reset);
    if bindings::begin().is_err() {
        unsafe { fc_player_fatal(c"Player roster already in use".as_ptr()) }
    }
    crate::stream_ffi::colours(r);
    level::catalogues(r);
    let (time, initial) = clock_ffi::Timeline::begin(clock_ffi::Host);
    if !level::local(r) {
        unsafe { fc_player_fatal(c"Network missions are unavailable".as_ptr()) }
    }
    level::start_notice(r);
    geometry::begin_roots(r, allocate);
    // Both seeds occupy a real slot in the replay tape.
    seed(1111);
    seed(initial);
    level::reset_weapons(r);
    scripts::initialize(r, random::primary);
    begin_level(r);
    crate::hud::font::reset(r);
    crate::stream_ffi::open(r, archive);
    r.set_u32(crate::mission::phase::COUNTDOWN, 0);
    entities(r);
    crate::effects_ffi::world(r).begin();
    strand::reset(r);
    crate::input_ffi::reset_shortcuts();
    time
}

pub(crate) fn release(r: Records<'_>) {
    crate::sound::enable(0);
    crate::stream_ffi::interrupt(r);
    crate::sound::reset();
    r.set_u32(r.u32(SESSION) + 0x60, 0);
    let results = r.u32(level::RESULTS);
    if results != 0 {
        storage::release(results);
    }
    strand::drain(r);
    crate::effects_ffi::world(r).end();
    level::release_fragments(r, storage::release);
    crate::stream_ffi::close(r);
    scripts::stop(r);
    release_entities(r);
    SCHEDULER.clear(r, &actors_ffi::Host);
    if bindings::end().is_err() {
        unsafe { fc_player_fatal(c"Player roster still live after sweep".as_ptr()) }
    }
    level::end(r, storage::release);
    descriptors::clear(r, storage::release);
    crate::sound::reset();
    geometry::end_roots(r, storage::release);
    pool_ffi::release_pools();
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    use crate::{camera::View, catalogue_ffi::with_records, weapons::cadence};
    #[unsafe(no_mangle)]
    extern "C" fn fc_release_pyramid() {
        with_records(|r| level::release_pyramid(r, storage::release))
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_reset_level_catalogues() {
        with_records(level::catalogues)
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_begin_level_math() {
        with_records(|r| geometry::begin_roots(r, allocate));
        random::seed(1111);
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_end_level_math() {
        with_records(|r| geometry::end_roots(r, storage::release))
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_reset_fire_configs() {
        with_records(|r| r.set_u32(cadence::COUNT, 0))
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_begin_level_data() {
        with_records(begin_level)
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_begin_level_entities() {
        with_records(entities)
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_release_fragments() {
        with_records(|r| level::release_fragments(r, storage::release))
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_end_level_entities() {
        with_records(release_entities)
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_end_level_data() {
        with_records(|r| level::end(r, storage::release))
    }
    #[unsafe(no_mangle)]
    extern "C" fn real_create_camera() -> u32 {
        with_records(|r| View::create(r, allocate))
    }
}
