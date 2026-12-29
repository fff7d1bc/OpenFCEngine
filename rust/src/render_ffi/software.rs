//! Only the platform owns the display lock. The scene observer receives
//! the original links before the software drawing pass changes vertices.
#[cfg(feature = "module-tests")]
mod module_tests;
use crate::{
    heap_ffi,
    records::Records,
    render::software::submit::{self, Display},
};
unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_session_draw(head: u32);
    fn fc_player_fatal(format: *const core::ffi::c_char, ...) -> !;
}
pub(crate) struct Surface;
impl Display for Surface {
    fn capture(&self, r: Records<'_>, full: bool) {
        super::wide::capture(r, full);
    }
    fn lock(&self, r: Records<'_>) {
        super::display::lock(r);
    }
    fn draw(&self, r: Records<'_>, head: u32) {
        // SAFETY: the session observes the locked display and original
        // packet links synchronously before any software edits.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_session_draw(head)
        }
        #[cfg(not(feature = "module-tests"))]
        crate::session_ffi::draw(head);
        if crate::render::software::draw(r, head, crate::stream_ffi::image()).is_err() {
            // SAFETY: a static diagnostic has no format arguments.
            unsafe {
                fc_player_fatal(c"textured software spans require an RGB565 display".as_ptr())
            }
        }
    }
    fn unlock(&self, r: Records<'_>) {
        super::display::unlock(r);
    }
}
pub(crate) fn setup(r: Records<'_>) {
    // SAFETY: the session checks the active pixel format after the tables.
    submit::setup(r, heap_ffi::allocate, crate::lifecycle::check_format);
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_packet_setup() {
    // SAFETY: the fixture owns the fresh heap.
    unsafe { crate::records::enter(setup) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn real_submit_view(slot: u32) {
    // SAFETY: a standalone host supplies and owns this display.
    unsafe { crate::records::enter(|r| submit::view(r, &Surface, slot)) }
}
