//! Construction and lifetime fixtures interpose on these four operations.
//! The real pool checks call the Rust implementation through real_* instead.
use crate::pool::Route;
#[unsafe(no_mangle)]
extern "C" fn fc_test_reset_active() {
    crate::actors::SCHEDULER.active.reset();
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_active_count() -> u32 {
    crate::actors::SCHEDULER.active.count() as u32
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_set_active_count(count: u32) {
    crate::actors::SCHEDULER.active.set_count(count);
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_active_limit() -> u32 {
    crate::actors::SCHEDULER.active.limit() as u32
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_set_active_limit(limit: u32) {
    crate::actors::SCHEDULER.active.set_limit(limit);
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_active_slot(slot: u32) -> u32 {
    crate::actors::SCHEDULER
        .active
        .get(slot)
        .map_or(0, crate::actors::Actor::key)
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_set_active_slot(slot: u32, actor: u32) {
    crate::actors::SCHEDULER
        .active
        .set(slot, crate::actors::Actor::at(actor));
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_actor_serial() -> u32 {
    crate::actors::SCHEDULER.last_issued()
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_seed_actor_serial(value: u32) {
    crate::actors::SCHEDULER.seed_serial(value);
}

unsafe extern "C" {
    fn fc_arena_crowded() -> i32;
    fn fc_pool_alloc(bytes: u32, kind: u32) -> u32;
    fn fc_pool_free(key: u32);
    fn fc_pool_take(key: u32) -> u32;
    fn fc_pool_return(pool: u32, key: u32);
}

// SAFETY: fixture callbacks take only values, with one live fixture per process.
pub fn allocate(bytes: u32, route: Route) -> u32 {
    let code = match route {
        Route::Heap => 0,
        Route::High => 1,
        Route::Low => 2,
        Route::Actor => 3,
    };
    unsafe { fc_pool_alloc(bytes, code) }
}
pub fn release(key: u32) {
    unsafe { fc_pool_free(key) }
}
pub fn take(key: u32) -> u32 {
    unsafe { fc_pool_take(key) }
}
pub fn give_back(pool: u32, key: u32) {
    unsafe { fc_pool_return(pool, key) }
}

// Size calculations are checked independently at both u32 boundaries.
#[unsafe(no_mangle)]
extern "C" fn fc_game_block_size(bytes: u32) -> u32 {
    crate::heap::payload(bytes).unwrap_or_default()
}
#[unsafe(no_mangle)]
extern "C" fn fc_game_buffer_size(bytes: u32) -> u32 {
    crate::heap::prefixed(bytes).unwrap_or_default()
}
#[unsafe(no_mangle)]
extern "C" fn fc_game_allocate_buffer(bytes: u32) -> u32 {
    crate::heap_ffi::buffer(bytes)
}
#[unsafe(no_mangle)]
extern "C" fn fc_game_release_buffer(key: u32) {
    crate::heap_ffi::release_buffer(key);
}

use crate::{actors::Actor, records::Records};
unsafe extern "C" {
    fn trap_find_actor_by_id(id: u32) -> u32;
    fn trap_create_remains(actor: u32) -> u32;
    fn trap_retire_actor(actor: u32);
}

// SAFETY: the fatal impact test owns these local callbacks. Each step
// asserts the published flags before it is allowed to proceed.
pub fn by_id(_: Records<'_>, id: u32) -> Option<Actor> {
    Actor::at(unsafe { trap_find_actor_by_id(id) })
}
pub fn remains(_: Records<'_>, actor: Actor) {
    unsafe {
        trap_create_remains(actor.key());
    }
}
pub fn retire(_: Records<'_>, actor: Actor) {
    unsafe {
        trap_retire_actor(actor.key());
    }
}

unsafe extern "C" {
    fn fc_end_actor(actor: u32, retire: u8, emit: u8) -> u32;
}

pub(crate) fn player(_: Records<'_>, actor: Actor, effects: bool) -> bool {
    // SAFETY: the isolated player fixture can replace the pilot on return.
    unsafe { fc_end_actor(actor.key(), 0, effects.into()) != 0 }
}
pub(crate) fn end(_: Records<'_>, key: u32) -> u32 {
    // SAFETY: the isolated actor fixture observes a fatal hit.
    unsafe { fc_end_actor(key, 1, 1) }
}

// The player world records requests before any effect bank lookup.
// The impact test forwards the same call into the actual effect selector.
pub(crate) mod impact {
    use super::{Actor, Records};
    use core::ffi::c_void;
    unsafe extern "C" {
        fn fixture_emit_impact(selector: u8, key: u32, data: *const c_void, mask: u16, mode: u32);
    }

    pub(crate) unsafe fn emit(
        _: Records<'_>,
        actor: Actor,
        selector: u8,
        data: *const c_void,
        mask: u16,
        mode: u32,
    ) {
        // SAFETY: the observer consumes the optional placement during this call.
        unsafe { fixture_emit_impact(selector, actor.key(), data, mask, mode) }
    }
}

pub fn crowded() -> bool {
    // SAFETY: the isolated arena returns its current mode.
    unsafe { fc_arena_crowded() == 1 }
}
