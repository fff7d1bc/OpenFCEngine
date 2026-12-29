//! SDL window information used only when a pointer sweep is active.
use crate::mainmenu::motion::Display;
use core::ffi::c_void;

use super::video::{
    SDL_GetCurrentDisplayMode, SDL_GetDisplayForWindow, SDL_GetTicksNS, SDL_GetWindowFlags,
};

pub(crate) fn now() -> u64 {
    // SAFETY: SDL clock reads need no caller state.
    unsafe { SDL_GetTicksNS() }
}

pub(crate) struct Window(*mut c_void);
impl Window {
    /// The caller retains the active SDL window for this period query.
    pub(crate) unsafe fn borrow(window: *mut c_void) -> Self {
        Self(window)
    }
}

impl Display for Window {
    fn now(&self) -> u64 {
        now()
    }
    fn visible(&self) -> bool {
        const HIDDEN: u64 = 8;
        const MINIMIZED: u64 = 0x40;
        const FOCUS: u64 = 0x200;
        // SAFETY: the main thread keeps the window open through this call.
        let flags = unsafe { SDL_GetWindowFlags(self.0) };
        flags & (FOCUS | HIDDEN | MINIMIZED) == FOCUS
    }
    fn refresh(&self) -> f32 {
        // SAFETY: copy the SDL-owned value before another video call.
        unsafe {
            SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(self.0))
                .as_ref()
                .map_or(0.0, |mode| mode.refresh)
        }
    }
}
