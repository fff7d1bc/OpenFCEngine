//! Sole borrow of the world page during initialization. No service is
//! invoked until the tables and the labels they point to are complete.
use crate::defaults::{PAGE, World};

mod math {
    unsafe extern "C" {
        pub(super) fn atan(value: f64) -> f64;
        pub(super) fn sin(value: f64) -> f64;
        pub(super) fn sqrt(value: f64) -> f64;
    }
}

// Use the same scalar operations as the original fixed-point table builder.
pub(super) fn atan(x: f64) -> f64 {
    unsafe { math::atan(x) }
}
pub(super) fn sin(x: f64) -> f64 {
    unsafe { math::sin(x) }
}
pub(super) fn sqrt(x: f64) -> f64 {
    unsafe { math::sqrt(x) }
}

unsafe fn page<'a>(p: *mut u8) -> World<'a> {
    // SAFETY: world creation and the individual test callers supply one
    // exclusive, initialized page. The view never escapes the call.
    World::new(unsafe { &mut *p.cast::<[u8; PAGE]>() })
}

/// Startup does not create any world state until all nine menu sounds
/// have been read from the owner's copy and verified as one bank.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_compiled_boot() -> i32 {
    if !crate::sound_bank_ffi::ready() {
        return 0;
    }
    let p = crate::records::storage::begin();
    if p.is_null() {
        return 0;
    }
    // SAFETY: begin published an exclusive, writable world region.
    unsafe { page(p) }.initialize();
    let identity = crate::sound_bank::layout::IDENTITY.to_str().unwrap();
    crate::log!("engine init=compiled-v1 digest={} imports=0", identity);
    1
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_initial_values(p: *mut u8) {
    unsafe { page(p) }.initialize()
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_geo_math(p: *mut u8) {
        unsafe { page(p) }.math()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_geo_views(p: *mut u8) {
        unsafe { page(p) }.views()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_geo_terrain(p: *mut u8) {
        unsafe { page(p) }.terrain()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_init_geometry(p: *mut u8) {
        unsafe { page(p) }.geometry()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_init_language(p: *mut u8) {
        unsafe { page(p) }.language()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_init_controls(p: *mut u8) {
        unsafe { page(p) }.controls()
    }
}
