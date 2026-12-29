//! Desktop calls that may replace input state or request another paint.
//! Keep static cache access and borrowed menu data out of these calls.
use super::{Handle, Label};
use crate::{
    input::controller::Mode,
    sdl_ffi::{
        events::{self, Event},
        video::*,
    },
};
use core::{
    ffi::CStr,
    ptr,
    sync::atomic::{AtomicBool, AtomicU32, Ordering::Relaxed},
};

pub(super) use crate::input::controller::monitor::Capture;
pub(super) use crate::input_ffi::pad::{connected, pump};
#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_screen_present();
    fn fc_post_close();
    fn fc_key_bits(key: u32) -> u8;
    fn fc_set_held_key(key: u32, down: i32);
}

pub(super) fn clear_keys() {
    #[cfg(not(feature = "module-tests"))]
    crate::input_ffi::clear_keys();
    #[cfg(feature = "module-tests")]
    // SAFETY: the desktop harness owns the simulated key state.
    unsafe {
        for key in 1..=255 {
            if fc_key_bits(key) & 0x80 != 0 {
                fc_set_held_key(key, 0)
            }
        }
    }
}
pub(super) fn present() {
    #[cfg(not(feature = "module-tests"))]
    crate::sdl_ffi::screen::fc_screen_present();
    #[cfg(feature = "module-tests")]
    // SAFETY: the fixture dispatches the same modal paint callback.
    unsafe {
        fc_screen_present()
    }
}
pub(super) fn close() {
    #[cfg(not(feature = "module-tests"))]
    crate::input_ffi::fc_post_close();
    #[cfg(feature = "module-tests")]
    // SAFETY: record one close request on the fixture thread.
    unsafe {
        fc_post_close()
    }
}

pub(super) fn closing() -> bool {
    crate::input_ffi::closing()
}
pub(super) fn begin_capture(device: u32) -> Option<Capture> {
    pump(Mode::Off);
    crate::input_ffi::pad::capture(device)
}

static PAD_HINTS: AtomicBool = AtomicBool::new(false);
pub(super) fn disconnect() {
    PAD_HINTS.store(false, Relaxed)
}
pub(super) fn pad_hints() -> bool {
    PAD_HINTS.load(Relaxed) && connected()
}
pub(super) fn update_hints(event: &Event) -> bool {
    if event.kind() != events::MOUSE_DOWN && !matches!(event.key_press(), Some((_, _, false))) {
        return false;
    }
    let now = event.sent_press();
    PAD_HINTS.swap(now, Relaxed) != now
}

pub(super) fn cursor(show: bool) {
    // SAFETY: visibility belongs to the SDL thread.
    unsafe {
        if show {
            events::SDL_ShowCursor()
        } else {
            events::SDL_HideCursor()
        }
    };
}
pub(super) struct Pointer(bool);
impl Pointer {
    pub fn save() -> Self {
        // SAFETY: saved and restored on the same SDL thread.
        Self(unsafe { events::SDL_CursorVisible() })
    }
}
impl Drop for Pointer {
    fn drop(&mut self) {
        cursor(self.0)
    }
}
pub(super) struct Typing(Handle);
impl Typing {
    pub fn enter(window: Handle) -> Option<Self> {
        // SAFETY: a synchronous visit keeps this game window alive.
        unsafe {
            if SDL_TextInputActive(window) {
                return Some(Self(ptr::null_mut()));
            }
            SDL_StartTextInput(window).then(|| Self(window))
        }
    }
}
impl Drop for Typing {
    fn drop(&mut self) {
        // SAFETY: restore only the state changed by this editor.
        if !self.0.is_null() {
            unsafe { SDL_StopTextInput(self.0) };
        }
    }
}

type Driver = Option<extern "C" fn() -> i32>;
#[derive(Clone, Copy)]
struct Config {
    drive: Driver,
    scripted: bool,
    root: [u8; 2048],
    build: [u8; 128],
}
static CONFIG: crate::exclusive::State<Config> = crate::exclusive::State::new(Config {
    drive: None,
    scripted: false,
    root: [0; 2048],
    build: [0; 128],
});
static SEQUENCE: AtomicU32 = AtomicU32::new(0);

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_panel_start(
    scripted: i32,
    drive: Driver,
    captures: Label,
    build: Label,
) {
    disconnect();
    CONFIG.try_with(|config| {
        config.drive = drive;
        config.scripted = scripted != 0 && !captures.is_null();
        for (src, dst) in [
            (build, config.build.as_mut_slice()),
            (captures, config.root.as_mut_slice()),
        ] {
            dst.fill(0);
            if !src.is_null() {
                // SAFETY: the frontend lends both terminated labels for
                // initialization. Neither source pointer is retained.
                let bytes = unsafe { CStr::from_ptr(src) }.to_bytes();
                let n = bytes.len().min(dst.len() - 1);
                dst[..n].copy_from_slice(&bytes[..n]);
            }
        }
    });
}
pub(super) fn drive() -> bool {
    CONFIG
        .try_with(|c| c.drive)
        .flatten()
        .is_none_or(|driver| driver() != 0)
}
pub(super) fn build() -> [u8; 128] {
    CONFIG.try_with(|c| c.build).unwrap_or([0; 128])
}
pub(super) fn capture() -> bool {
    CONFIG.try_with(|c| c.scripted).unwrap_or(false)
}
pub(super) fn capture_path() -> [u8; 2048] {
    let mut path = CONFIG.try_with(|c| c.root).unwrap_or([0; 2048]);
    let first = path.iter().position(|&b| b == 0).unwrap_or(path.len() - 1);
    let index = SEQUENCE.fetch_add(1, Relaxed);
    let suffix = crate::panel::Text::<32>::new(format_args!("/panel-{index:03}.bmp"));
    let bytes = suffix.as_c_str().to_bytes();
    let n = bytes.len().min(path.len() - first - 1);
    path[first..first + n].copy_from_slice(&bytes[..n]);
    path
}
