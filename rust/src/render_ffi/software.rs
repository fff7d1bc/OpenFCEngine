//! Only the platform owns the display lock. The scene observer receives
//! the original links before the software drawing pass changes vertices.
#[cfg(feature = "module-tests")]
mod module_tests;
use crate::{
    heap_ffi,
    records::Records,
    render::{
        software::{
            self, BACK_BITS, BACK_PITCH, HEIGHT,
            submit::{self, Display},
        },
        wide::{PilotView, pilot_view},
    },
};
unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_session_draw(head: u32);
    fn fc_player_fatal(format: *const core::ffi::c_char, ...) -> !;
}
pub(crate) struct Surface;

fn paint(r: Records<'_>, head: u32) -> Result<(), software::NeedsRgb565> {
    let image = crate::stream_ffi::image();
    let view = pilot_view(r);
    if view == PilotView::Shared {
        return software::draw(r, head, image);
    }
    // submit::packets just installed the full surface and prepended an
    // empty bucket, extent and origin. Both observers saw that prefix.
    let origin = r.u32(r.u32(head));
    let body = r.u32(origin);
    if view == PilotView::Selected {
        // The reused back buffer can still hold a map or an older view,
        // especially at the edges if the wider projection was refused.
        let pixels = r.u32(BACK_BITS);
        if pixels != 0 {
            r.clear(pixels, (r.u32(BACK_PITCH) * r.u32(HEIGHT)) as usize);
            let list = super::wide::with(|camera| camera.head().unwrap_or(body));
            software::draw(r, list, image)?;
        }
    }
    // Execute the two controls even on the hidden half. This leaves the
    // original viewport, frame pointer and links in place for unlock.
    r.set_u32(origin, 0);
    let result = software::draw(r, head, image);
    r.set_u32(origin, body);
    result
}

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
        if paint(r, head).is_err() {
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
