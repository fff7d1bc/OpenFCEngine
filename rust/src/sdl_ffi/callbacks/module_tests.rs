//! The desktop fixtures install and retire C callbacks independently.
//! Copy the table on the window thread between deliveries. A handler
//! may remove itself during a nested pump.
use super::*;
use core::ffi::c_char;

type Mouse = unsafe extern "C" fn(*mut i32, *mut i32, i32) -> i32;
type Wheel = unsafe extern "C" fn(i32) -> i32;
type Render = unsafe extern "C" fn(Handle);
type Query = unsafe extern "C" fn() -> i32;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub(crate) struct Player {
    accept_renderer: Option<unsafe extern "C" fn(Handle) -> i32>,
    cursor: Option<Query>,
    pub opening_input: Option<Consume>,
    input_filter: Option<unsafe extern "C" fn(*const Event, i32) -> i32>,
    mouse: Option<Mouse>,
    wheel: Option<Wheel>,
    toggle: Option<unsafe extern "C" fn()>,
    settings_changed: Option<unsafe extern "C" fn(*const c_char, i32, i32)>,
    poll: Option<unsafe extern "C" fn()>,
    defer: Option<unsafe extern "C" fn(i32, i32, u32) -> i32>,
    frame: Option<unsafe extern "C" fn(*const u8, i32, i32, i32, i32)>,
    scene: Option<unsafe extern "C" fn(i32, i32, i32, i32) -> i32>,
    original_play: Option<Query>,
    software_picture: Option<unsafe extern "C" fn() -> *const u8>,
    modal: Option<Paint>,
    pub paint: Option<Paint>,
    retire_setup: Option<Render>,
    show: Option<Render>,
}
const _: () = assert!(size_of::<Player>() == 18 * size_of::<Handle>());

unsafe extern "C" {
    static mut fc_screen_player: Player;
}
pub(crate) fn player() -> Player {
    // SAFETY: C installs static function pointers on this thread. Never
    // retain a reference to the shared table while invoking a callback.
    unsafe { fc_screen_player }
}
pub(crate) fn setup(paint: Paint, mouse: Mouse, wheel: Wheel, retire: Render) {
    // SAFETY: setup runs exclusively with event dispatch on the SDL thread.
    unsafe {
        fc_screen_player.paint = Some(paint);
        fc_screen_player.mouse = Some(mouse);
        fc_screen_player.wheel = Some(wheel);
        fc_screen_player.retire_setup = Some(retire);
    }
}
pub(crate) fn clear() {
    // SAFETY: retirement precedes renderer teardown on the owning thread.
    unsafe { fc_screen_player = Player::default() }
}
pub(crate) fn opening(handler: Option<Consume>) {
    // SAFETY: the game thread owns both the opening image and its pump.
    unsafe {
        fc_screen_player.opening_input = handler;
    }
}
pub(crate) fn filter(handler: unsafe extern "C" fn(*const Event, i32) -> i32) {
    // SAFETY: installed during startup before event dispatch begins.
    unsafe {
        fc_screen_player.input_filter = Some(handler);
    }
}

// SAFETY: the C fixtures install static functions and run on the SDL
// thread. Each pointer argument is borrowed only for this invocation.
impl Player {
    pub(crate) fn has_renderer(self) -> bool {
        self.accept_renderer.is_some()
    }
    pub(crate) unsafe fn accept_renderer(self, r: Handle) -> bool {
        self.accept_renderer
            .is_none_or(|accept| unsafe { accept(r) != 0 })
    }
    pub(crate) fn cursor(self) -> bool {
        self.cursor.is_some_and(|f| unsafe { f() != 0 })
    }
    pub(crate) fn poll(self) {
        if let Some(poll) = self.poll {
            unsafe { poll() }
        }
    }
    pub(crate) fn has_filter(self) -> bool {
        self.input_filter.is_some()
    }
    pub(crate) fn filter(self, event: &Event, key: u8) -> Option<bool> {
        self.input_filter
            .map(|f| unsafe { f(event, key.into()) != 0 })
    }
    pub(crate) fn mouse(self, x: &mut i32, y: &mut i32, action: i32) -> bool {
        self.mouse
            .is_some_and(|mouse| unsafe { mouse(x, y, action) != 0 })
    }
    pub(crate) fn wheel(self, steps: i32) {
        if let Some(wheel) = self.wheel {
            unsafe { wheel(steps) };
        }
    }
    pub(crate) fn toggle(self) -> bool {
        let Some(toggle) = self.toggle else {
            return false;
        };
        unsafe { toggle() };
        true
    }
    pub(crate) fn settings(self, scale: &CStr, bars: bool, fullscreen: bool) {
        if let Some(notify) = self.settings_changed {
            unsafe { notify(scale.as_ptr(), bars.into(), fullscreen.into()) }
        }
    }
    pub(crate) fn original(self) -> bool {
        self.original_play.is_none_or(|f| unsafe { f() != 0 })
    }
    pub(crate) fn defer(self, flip: bool, unchanged: bool, elapsed: u32) -> Option<bool> {
        self.defer
            .map(|f| unsafe { f(flip.into(), unchanged.into(), elapsed) != 0 })
    }
    pub(crate) unsafe fn frame(self, data: *const u8, w: i32, h: i32, pitch: i32) {
        if let Some(observe) = self.frame {
            unsafe { observe(data, w, h, pitch, 16) }
        }
    }
    pub(crate) fn scene(self, w: i32, h: i32, ow: i32, oh: i32) -> bool {
        self.scene
            .is_some_and(|scene| unsafe { scene(w, h, ow, oh) != 0 })
    }
    pub(crate) fn has_picture(self) -> bool {
        self.software_picture.is_some()
    }
    pub(crate) fn picture(self) -> *const u8 {
        self.software_picture
            .map_or(core::ptr::null(), |f| unsafe { f() })
    }
    pub(crate) unsafe fn modal(self, r: Handle, t: Handle, fit: &Rect, w: i32, h: i32) -> bool {
        self.modal
            .is_some_and(|paint| unsafe { paint(r, t, fit, w, h) != 0 })
    }
    pub(crate) unsafe fn retire(self, renderer: Handle) {
        if let Some(retire) = self.retire_setup {
            unsafe { retire(renderer) }
        }
    }
    pub(crate) unsafe fn show(self, renderer: Handle) -> bool {
        let Some(show) = self.show else { return false };
        unsafe { show(renderer) }
        true
    }
}
