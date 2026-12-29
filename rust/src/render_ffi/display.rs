//! The host borrows the front pixels until the next publication or an
//! explicit unbind. It never owns either allocation. Do not retain an
//! exclusive state borrow over a refresh, session notification or poll.
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::{
    exclusive::State,
    heap_ffi, input_ffi,
    records::Records,
    render::{
        display::{self, Display},
        surface::{Storage, Surface},
    },
};

#[cfg(not(feature = "module-tests"))]
use crate::sdl_ffi::screen;

#[cfg(feature = "module-tests")]
mod screen {
    unsafe extern "C" {
        #[link_name = "fc_screen_bind_surface"]
        pub(super) fn bind(pixels: *const u8, width: i32, height: i32, pitch: i32);
        #[link_name = "fc_screen_publish_surface"]
        pub(super) fn publish(pixels: *const u8, flip: i32);
        fn fc_screen_desktop(width: *mut i32, height: *mut i32) -> i32;
    }
    pub(super) fn desktop() -> crate::render::output::Pixels {
        let mut size = crate::render::output::Pixels::default();
        // SAFETY: both outputs remain live until the host returns.
        unsafe {
            fc_screen_desktop(&mut size.w, &mut size.h);
        }
        size
    }
}
#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_session_present();
    #[cfg(feature = "module-tests")]
    fn fc_session_unlock();
}

static DISPLAY: State<Display> = State::new(Display::new());
pub(super) struct Host;

impl Storage for Host {
    fn allocate(&self, bytes: u32) -> u32 {
        heap_ffi::allocate(bytes)
    }
    fn release(&self, base: u32) {
        heap_ffi::release(base);
    }
}
impl display::Host for Host {
    fn state(&self) -> Display {
        DISPLAY.try_with(|d| *d).expect("display already changing")
    }
    fn store(&self, display: Display) {
        DISPLAY
            .try_with(|d| *d = display)
            .expect("display already changing");
    }
    fn bind(&self, r: Records<'_>, front: Option<Surface>) {
        // SAFETY: both allocations belong to this display. Closing always
        // clears the host's address before either allocation is released.
        unsafe {
            if let Some(front) = front {
                let layout = front.layout;
                let p = r.host_buffer(front.base, layout.bytes() as usize);
                screen::bind(p, layout.width, layout.height, layout.pitch as i32);
            } else {
                screen::bind(core::ptr::null(), 0, 0, 0);
            }
        }
    }
    fn publish(&self, r: Records<'_>, front: Surface, flip: bool) {
        let p = r.host_buffer(front.base, front.layout.bytes() as usize);
        // SAFETY: only the current front allocation is published. A flip
        // exchanges two surfaces of the same size before this call.
        unsafe { screen::publish(p, flip.into()) }
    }
    fn desktop(&self) -> (i32, i32) {
        let size = screen::desktop();
        (size.w, size.h)
    }
    fn present(&self) {
        // SAFETY: the session observes the active display synchronously.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_session_present()
        }
        #[cfg(not(feature = "module-tests"))]
        crate::session_ffi::present()
    }
    fn unlock(&self) {
        // SAFETY: the session observes the still-locked back buffer.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_session_unlock()
        }
        #[cfg(not(feature = "module-tests"))]
        crate::session_ffi::unlock()
    }
    fn invalidate(&self, r: Records<'_>) {
        input_ffi::invalidate();
        // A resize can receive the only Close event during loading.
        // Consume it through the same exit path as an ordinary frame.
        input_ffi::window::process(r);
    }
}

pub(crate) fn lock(r: Records<'_>) {
    display::lock(r, &Host);
}
pub(crate) fn unlock(r: Records<'_>) {
    display::unlock(r, &Host);
}
pub(crate) fn fill(r: Records<'_>, colour: u32) {
    display::fill(r, &Host, colour);
}
pub(crate) fn bars(r: Records<'_>) {
    display::bars(r, &Host);
}
pub(crate) fn clear_back(r: Records<'_>, colour: u32) {
    display::clear_back(r, &Host, colour);
}
pub(crate) fn present(r: Records<'_>, clear: bool, colour: u32) -> u32 {
    display::present(r, &Host, clear, colour)
}
pub(crate) fn setup(r: Records<'_>, w: u32, h: u32, full: u8, system: u8) -> bool {
    display::setup(r, &Host, w, h, full, system)
}

#[cfg(feature = "module-tests")]
fn records<T>(f: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: the remaining menu and startup callers run on the game
    // thread with a live directory through display shutdown.
    unsafe { enter(f) }
}

pub(crate) fn close(r: Records<'_>) {
    display::close(r, &Host);
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_display_close_buffers() {
    records(close)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_display_fill(colour: u32) {
    records(|r| fill(r, colour))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_display_status() -> u32 {
    records(display::status)
}
pub(crate) fn start(r: Records<'_>) -> u32 {
    display::start(r, &Host)
}
pub(crate) fn pick_resolution(r: Records<'_>) {
    display::pick_resolution(r, &Host)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_display_setup(w: u32, h: u32, full: u8, system: u8) -> i32 {
    records(|r| setup(r, w, h, full, system).into())
}
pub(crate) fn select(r: Records<'_>, full: u8) -> bool {
    display::select(r, &Host, full)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_test_display_present(clear: i32, colour: u32) -> u32 {
    records(|r| present(r, clear != 0, colour))
}
