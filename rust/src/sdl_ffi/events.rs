//! Shared SDL 3 event storage for the active desktop window. Only read an
//! event member after checking its type. All flag bytes remain integers.
use crate::input::scan::{Modifiers, Scan};

pub const QUIT: u32 = 0x100;
pub const WINDOW_FIRST: u32 = 0x202;
pub const WINDOW_LAST: u32 = 0x21a;
pub const EXPOSED: u32 = 0x204;
pub const RESIZED: u32 = 0x206;
pub const PIXELS_CHANGED: u32 = 0x207;
pub const RESTORED: u32 = 0x20b;
pub const FOCUS_GAINED: u32 = 0x20e;
pub const FOCUS_LOST: u32 = 0x20f;
pub const SCALE_CHANGED: u32 = 0x214;
pub const CLOSE: u32 = 0x210;
pub const KEY_DOWN: u32 = 0x300;
pub const KEY_UP: u32 = 0x301;
pub const EDITING: u32 = 0x302;
pub const TEXT: u32 = 0x303;
pub const CANDIDATES: u32 = 0x307;
pub const MOTION: u32 = 0x400;
pub const MOUSE_DOWN: u32 = 0x401;
pub const MOUSE_UP: u32 = 0x402;
pub const WHEEL: u32 = 0x403;
pub const PAD_DOWN: u32 = 0x651;
pub const PAD_UP: u32 = 0x652;
pub const START: u8 = 6;
pub(crate) mod controller;
#[cfg(not(feature = "module-tests"))]
pub(crate) mod probe;

#[derive(Clone, Copy)]
#[repr(C)]
struct Header {
    kind: u32,
    reserved: u32,
    timestamp: u64,
}

#[derive(Clone, Copy)]
#[repr(C)]
struct Window {
    header: Header,
    id: u32,
}

#[derive(Clone, Copy)]
#[repr(C)]
struct Keyboard {
    header: Header,
    window: u32,
    which: u32,
    scan: u32,
    key: u32,
    modifiers: u16,
    raw: u16,
    down: u8,
    repeat: u8,
}

#[derive(Clone, Copy)]
#[repr(C)]
struct PadButton {
    header: Header,
    which: u32,
    button: u8,
    down: u8,
    padding: [u8; 2],
}

#[derive(Clone, Copy)]
#[repr(C)]
struct Text {
    header: Header,
    window: u32,
    text: *const core::ffi::c_char,
}
#[derive(Clone, Copy)]
#[repr(C)]
struct Mouse {
    header: Header,
    window: u32,
    which: u32,
    state: u32,
    x: f32,
    y: f32,
    xrel: f32,
    yrel: f32,
}
#[derive(Clone, Copy)]
#[repr(C)]
struct MouseButton {
    header: Header,
    window: u32,
    which: u32,
    button: u8,
    down: u8,
    clicks: u8,
    padding: u8,
    x: f32,
    y: f32,
}
#[derive(Clone, Copy)]
#[repr(C)]
struct Wheel {
    header: Header,
    window: u32,
    which: u32,
    x: f32,
    y: f32,
    direction: u32,
    mouse_x: f32,
    mouse_y: f32,
    integer_x: i32,
    integer_y: i32,
}
#[derive(Clone, Copy)]
#[repr(C)]
pub(crate) union Event {
    text: Text,
    motion: Mouse,
    button: MouseButton,
    wheel: Wheel,
    header: Header,
    window: Window,
    key: Keyboard,
    pad: PadButton,
    axis: controller::Axis,
    space: [u64; 16],
}

pub(crate) type Filter = unsafe extern "C" fn(*mut core::ffi::c_void, *mut Event) -> bool;
unsafe extern "C" {
    pub(crate) fn SDL_AddEventWatch(callback: Filter, context: *mut core::ffi::c_void) -> bool;
    pub(crate) fn SDL_RemoveEventWatch(callback: Filter, context: *mut core::ffi::c_void);
    fn SDL_PollEvent(event: *mut Event) -> bool;
    fn SDL_WaitEventTimeout(event: *mut Event, ms: i32) -> bool;
    pub(crate) fn SDL_CursorVisible() -> bool;
    pub(crate) fn SDL_ShowCursor() -> bool;
    pub(crate) fn SDL_HideCursor() -> bool;
}

impl Event {
    pub fn poll() -> Option<Self> {
        let mut event = Self { space: [0; 16] };
        // SAFETY: SDL fills one aligned, writable event on the window thread.
        unsafe { SDL_PollEvent(&mut event) }.then_some(event)
    }
    pub fn set_quit(&mut self) {
        self.header.kind = QUIT;
    }
    pub fn is_window(&self) -> bool {
        (WINDOW_FIRST..=WINDOW_LAST).contains(&self.kind())
    }
    pub fn window_id(&self) -> Option<u32> {
        if self.is_window()
            || matches!(
                self.kind(),
                KEY_DOWN
                    | KEY_UP
                    | EDITING
                    | TEXT
                    | CANDIDATES
                    | MOTION
                    | MOUSE_DOWN
                    | MOUSE_UP
                    | WHEEL
            )
        {
            // SAFETY: these members share SDL's common event prefix
            // immediately followed by the window ID.
            Some(unsafe { self.window.id })
        } else {
            // Device changes, display events and application quit are global.
            None
        }
    }
    pub fn wait_window(ms: i32) -> Option<Self> {
        let mut event = Self { space: [0; 16] };
        // SAFETY: SDL fills one writable event on the window thread.
        (unsafe { SDL_WaitEventTimeout(&mut event, ms) } && super::window::owns(&event))
            .then_some(event)
    }
    pub fn wait(ms: i32) -> Option<Self> {
        // A modal visit drains the same events as the normal pump.
        // Complete the focus transition before accepting any new input.
        let event = Self::wait_window(ms)?;
        if event.is_window() {
            super::callbacks::player().filter(&event, 0);
        }
        Some(event)
    }
    pub fn motion(&self) -> Option<(f32, f32)> {
        if self.kind() != MOTION {
            return None;
        }
        // SAFETY: this is an SDL_MouseMotionEvent.
        let m = unsafe { self.motion };
        Some((m.x, m.y))
    }
    pub fn mouse_button(&self) -> Option<(u8, f32, f32)> {
        if !matches!(self.kind(), MOUSE_DOWN | MOUSE_UP) {
            return None;
        }
        // SAFETY: both button transitions use SDL_MouseButtonEvent.
        let m = unsafe { self.button };
        Some((m.button, m.x, m.y))
    }
    pub fn wheel(&self) -> Option<(i32, bool)> {
        if self.kind() != WHEEL {
            return None;
        }
        // SAFETY: this is an SDL_MouseWheelEvent.
        let w = unsafe { self.wheel };
        Some((w.integer_y, w.direction == 1))
    }
    pub fn pad_button(&self) -> Option<(u32, u8)> {
        if !matches!(self.kind(), PAD_DOWN | PAD_UP) {
            return None;
        }
        // SAFETY: both transitions have the SDL_GamepadButtonEvent layout.
        let pad = unsafe { self.pad };
        Some((pad.which, pad.button))
    }
    /// Read before another pump and release this slice before polling.
    pub unsafe fn text(&self) -> Option<&[u8]> {
        if self.kind() != TEXT {
            return None;
        }
        // SAFETY: SDL retains this text until the next event pump.
        let p = unsafe { self.text.text };
        (!p.is_null()).then(|| unsafe { core::ffi::CStr::from_ptr(p) }.to_bytes())
    }
    pub fn kind(&self) -> u32 {
        // SAFETY: every SDL event starts with the type word.
        unsafe { self.header.kind }
    }
    pub fn pad_press(&self) -> Option<u8> {
        // SAFETY: only the button-down member reads this byte.
        if self.kind() != PAD_DOWN {
            return None;
        }
        Some(unsafe { self.pad.button })
    }
    pub fn key_press(&self) -> Option<(Scan, Modifiers, bool)> {
        if self.kind() == KEY_DOWN {
            self.keyboard()
        } else {
            None
        }
    }
    pub fn keyboard(&self) -> Option<(Scan, Modifiers, bool)> {
        if !matches!(self.kind(), KEY_DOWN | KEY_UP) {
            return None;
        }
        // SAFETY: the type selects the keyboard layout.
        let key = unsafe { self.key };
        Some((
            Scan(key.scan),
            Modifiers(u32::from(key.modifiers)),
            key.repeat != 0,
        ))
    }
}
