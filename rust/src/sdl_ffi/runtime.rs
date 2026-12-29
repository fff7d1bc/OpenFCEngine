//! SDL subsystem references and process-wide environment settings.
use core::ffi::{c_char, c_void};

unsafe extern "C" {
    pub(crate) fn SDL_InitSubSystem(flags: u32) -> bool;
    pub(crate) fn SDL_QuitSubSystem(flags: u32);
    pub(crate) fn SDL_getenv(name: *const c_char) -> *const c_char;
    #[cfg(not(feature = "module-tests"))]
    pub(crate) fn SDL_GetClipboardText() -> *mut c_char;
    pub(crate) fn SDL_free(p: *mut c_void);
    #[cfg(windows)]
    pub(crate) fn SDL_SetHintWithPriority(
        name: *const c_char,
        value: *const c_char,
        priority: i32,
    ) -> bool;
}
