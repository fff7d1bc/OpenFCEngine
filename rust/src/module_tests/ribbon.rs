//! The C caller fixtures supply observable sprite and floor operations.
use crate::{contacts::vector, geometry::Vec3, records::Records};
unsafe extern "C" {
    fn trap_spawn_ribbon_sprite(leaf: u32);
    fn trap_update_ribbon_sprite(leaf: u32);
    fn trap_release_ribbon_sprite(leaf: u32);
    fn trap_floor_height(
        point: *const Vec3,
        normal: *mut Vec3,
        material: *mut u32,
        support: *mut u32,
    ) -> i32;
}
pub fn start(_: Records<'_>, leaf: u32) {
    // SAFETY: the fixture sees a live leaf in the current record pool.
    unsafe {
        trap_spawn_ribbon_sprite(leaf);
    }
}
pub fn update(_: Records<'_>, leaf: u32) {
    // SAFETY: the fixture sees a live leaf in the current record pool.
    unsafe {
        trap_update_ribbon_sprite(leaf);
    }
}
pub fn release(_: Records<'_>, leaf: u32) {
    // SAFETY: release precedes returning the leaf to its pool.
    unsafe {
        trap_release_ribbon_sprite(leaf);
    }
}
pub fn floor(r: Records<'_>, point: u32) -> i32 {
    // SAFETY: the caller keeps the local point live for a synchronous height query.
    unsafe {
        trap_floor_height(
            &vector(r, point),
            core::ptr::null_mut(),
            core::ptr::null_mut(),
            core::ptr::null_mut(),
        )
    }
}
