//! The mission allocator and the record directory have separate lifetimes.
//! Heap buffers are raw backing regions. Mapping them cannot call back into
//! a game turn. All other callbacks happen outside the arena guard.
use crate::{
    mission::State,
    pool::{self, Arena, Route, Storage},
    records::{Records, enter},
};
struct Pages;
impl Storage for Pages {
    fn reserve(&self, size: u32) -> u32 {
        crate::heap_ffi::buffer(size)
    }
    fn release(&self, key: u32) {
        crate::heap_ffi::release_buffer(key);
    }
}

static ARENA: State<Arena> = State::new(Arena::empty());
fn with_arena<R>(use_arena: impl FnOnce(&mut Arena, Records<'_>) -> R) -> R {
    // SAFETY: every mission entry owns the live directory through this call.
    ARENA
        .try_with(|arena| unsafe { enter(|r| use_arena(arena, r)) })
        .expect("reentrant mission allocation")
}

pub(crate) fn begin() -> bool {
    with_arena(|a, _| a.begin(&Pages))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_arena_begin() -> i32 {
    begin().into()
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_arena_end"))]
pub(crate) extern "C" fn end() {
    with_arena(|a, _| a.end(&Pages))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_arena_reset() {
    reset()
}
pub(crate) fn reset() {
    with_arena(|a, r| a.reset(r, &Pages))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_arena_release_pools() {
    release_pools()
}
pub(crate) fn release_pools() {
    with_arena(|a, r| a.release_pools(r, &Pages))
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_arena_crowded")]
extern "C" fn fc_arena_crowded() -> i32 {
    crowded().into()
}
pub(crate) fn crowded() -> bool {
    with_arena(|a, _| a.crowded())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_pool_create(count: u32, width: u32, kind: u32) -> u32 {
    Route::from_code(kind).map_or(0, |route| create(count, width, route))
}

pub(crate) fn create(count: u32, width: u32, route: Route) -> u32 {
    with_arena(|a, r| a.create(r, &Pages, count, width, route))
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_pool_alloc")]
extern "C" fn fc_pool_alloc(bytes: u32, kind: u32) -> u32 {
    Route::from_code(kind).map_or(0, |route| allocate(bytes, route))
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_pool_free")]
extern "C" fn fc_pool_free(key: u32) {
    release(key)
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_pool_take")]
extern "C" fn fc_pool_take(key: u32) -> u32 {
    take(key)
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_pool_return")]
extern "C" fn fc_pool_return(key: u32, slot: u32) {
    give_back(key, slot)
}

pub(crate) fn allocate(bytes: u32, route: Route) -> u32 {
    with_arena(|a, r| a.allocate(r, &Pages, bytes, route))
}
pub(crate) fn release(key: u32) {
    with_arena(|a, r| a.free_record(r, &Pages, key));
}
pub(crate) fn take(key: u32) -> u32 {
    // SAFETY: these slots are leased only while their owning pool is alive.
    unsafe { enter(|r| pool::take(r, key)) }
}
pub(crate) fn give_back(key: u32, slot: u32) {
    // SAFETY: the owner returns one leased slot to its original pool.
    unsafe { enter(|r| pool::give_back(r, key, slot)) }
}

#[cfg(feature = "module-tests")]
pub(crate) use crate::module_tests::storage;
#[cfg(not(feature = "module-tests"))]
pub(crate) use crate::pool_ffi as storage;
