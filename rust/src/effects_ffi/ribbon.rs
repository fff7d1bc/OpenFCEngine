//! The renderer borrows the completed ribbon leaves.
use super::{Host, Message, dispatch};
use crate::{effects::ribbon::Services, pool::Route, pool_ffi::storage, random, records::Records};
#[cfg(feature = "module-tests")]
use crate::{effects::ribbon::Trail, records::enter};

#[cfg(feature = "module-tests")]
use crate::module_tests::ribbon as environment;

#[cfg(not(feature = "module-tests"))]
mod environment {
    pub use crate::sprites::trail::{release, start, update};
    use crate::{contacts::vector, records::Records};
    pub fn floor(r: Records<'_>, point: u32) -> i32 {
        crate::terrain::floor(r, vector(r, point), false, false).map_or(0, |s| s.height)
    }
}

impl Services for Host<'_> {
    fn allocate(&self, bytes: u32) -> u32 {
        storage::allocate(bytes, Route::High)
    }
    fn release(&self, block: u32) {
        storage::release(block);
    }
    fn notify(&self, handler: u32, owner: u32, method: u32, argument: u32, extra: u32) -> u32 {
        let message = Message {
            method,
            owner,
            argument,
            extra,
            overrides: core::ptr::null(),
        };
        // SAFETY: the live effect's handler consumes only keys and copied values.
        unsafe { dispatch(self.0, handler, message) }
    }
    fn draw(&self) -> u32 {
        random::primary()
    }
    fn spawn_sprite(&self, r: Records<'_>, leaf: u32) {
        environment::start(r, leaf);
    }
    fn move_sprite(&self, r: Records<'_>, leaf: u32) {
        environment::update(r, leaf);
    }
    fn release_sprite(&self, r: Records<'_>, leaf: u32) {
        environment::release(r, leaf);
    }
    fn floor(&self, r: Records<'_>, point: u32) -> i32 {
        environment::floor(r, point)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_update_ribbons(first: u32, ticks: u32) {
    // SAFETY: the generator sweep runs on the mission thread with live pages.
    unsafe { enter(|r| Trail::update(r, first, ticks, &Host(r))) }
}
