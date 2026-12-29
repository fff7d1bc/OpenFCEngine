//! Borrow a completed HD image from the GL or SDL GPU renderer. Device
//! objects and decoded camera storage belong to that renderer until close.
use crate::{
    render::{
        atlas::Page,
        decoder::{Camera, Stats},
        output::{FrameResult, PresentResult},
    },
    render_ffi::decoder::Frame,
    sdl_ffi::video::{Rect, Surface},
};
use core::ffi::{c_char, c_void};

pub(crate) type Handle = *mut c_void;
type Command = unsafe extern "C" fn(Handle);

/// Both backends supply Rust callbacks. The standalone C fixtures share
/// this layout. A zeroed table selects the software display.
#[derive(Clone, Copy, Default)]
#[repr(C)]
pub(crate) struct Backend {
    pub state: Handle,
    pub name: *const c_char,
    pub device: *const c_char,
    pub begin: Option<unsafe extern "C" fn(Handle) -> bool>,
    pub end: Option<Command>,
    pub close: Option<Command>,
    pub reset: Option<Command>,
    pub drop_targets: Option<Command>,
    pub setup: Option<unsafe extern "C" fn(Handle, bool) -> bool>,
    pub warm: Option<unsafe extern "C" fn(Handle, i32, i32) -> i32>,
    pub prepare: Option<unsafe extern "C" fn(Handle, i32, *const Page, *mut Stats)>,
    pub frame: Option<unsafe extern "C" fn(Handle, *const Frame, *mut Stats) -> FrameResult>,
    pub image: Option<unsafe extern "C" fn(Handle) -> u32>,
    pub preview: Option<unsafe extern "C" fn(Handle, i32, i32, *mut Stats) -> u32>,
    pub decoded: Handle,
    pub redraw:
        Option<unsafe extern "C" fn(Handle, *const Camera, *const Camera, *mut Stats) -> u32>,
    pub ribbon: Option<unsafe extern "C" fn(Handle, *const Surface, i32, i32) -> bool>,
    pub present: Option<unsafe extern "C" fn(Handle, *const Rect) -> PresentResult>,
    pub read: Option<unsafe extern "C" fn(Handle, u32) -> *mut Surface>,
}

#[cfg(not(feature = "module-tests"))]
pub(super) fn thread() -> u64 {
    // SAFETY: this queries only the calling thread.
    unsafe { crate::sdl_ffi::video::SDL_GetCurrentThreadID() }
}

/// Every successful begin owns exactly one end. Drop before releasing
/// the renderer on a permanent failure.
#[cfg(not(feature = "module-tests"))]
pub(super) struct Current(Backend);
#[cfg(not(feature = "module-tests"))]
impl Drop for Current {
    fn drop(&mut self) {
        if let Some(end) = self.0.end {
            // SAFETY: Current exists only while this renderer is active.
            unsafe { end(self.0.state) }
        }
    }
}
#[cfg(not(feature = "module-tests"))]
impl Backend {
    pub(super) fn attached(&self) -> bool {
        !self.state.is_null()
    }
    pub(super) fn enter(self, owner: u64) -> Option<Current> {
        if !self.attached() || owner != thread() {
            return None;
        }
        // SAFETY: only the owner enters an active backend.
        if self
            .begin
            .is_some_and(|begin| unsafe { !begin(self.state) })
        {
            return None;
        }
        Some(Current(self))
    }
    pub(super) fn current_image(&self) -> u32 {
        // SAFETY: the owner calls this inside an active context.
        unsafe { self.image.expect("backend image")(self.state) }
    }
    pub(super) fn read(&self, image: u32) -> *mut Surface {
        if image == 0 {
            return core::ptr::null_mut();
        }
        // SAFETY: the renderer checks its own opaque image identifiers.
        unsafe { self.read.expect("backend read")(self.state, image) }
    }
}
