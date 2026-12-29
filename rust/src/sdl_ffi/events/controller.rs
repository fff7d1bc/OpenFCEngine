//! SDL distinguishes physical events from those queued by the
//! controller adapter using the device field, including key releases.
use super::*;
use crate::input::controller::routing::Change;
use core::ffi::c_void;

const TAG: u32 = 0xfc0a0001;
const AXIS: u32 = 0x650;
const ADDED: u32 = 0x653;
const REMOVED: u32 = 0x654;
const REMAPPED: u32 = 0x655;
const STEAM_HANDLE_UPDATED: u32 = 0x65b;

#[repr(C)]
#[derive(Clone, Copy)]
pub(super) struct Axis {
    header: Header,
    which: u32,
    axis: u8,
    padding: [u8; 3],
    value: i16,
    reserved: u16,
}

unsafe extern "C" {
    pub(crate) fn SDL_FilterEvents(callback: Filter, context: *mut c_void);
    fn SDL_PushEvent(e: *mut Event) -> bool;
    pub(super) fn SDL_GetKeyFromScancode(scan: u32, modifiers: u16, key_event: bool) -> u32;
    fn SDL_WarpMouseInWindow(window: *mut c_void, x: f32, y: f32);
}

impl Event {
    pub(crate) fn sent_press(&self) -> bool {
        matches!(self.kind(), KEY_DOWN | MOUSE_DOWN) && self.controller_source()
    }
    pub(crate) fn controller_source(&self) -> bool {
        // SAFETY: the event tag determines the field that contains the source.
        unsafe {
            match self.kind() {
                KEY_DOWN | KEY_UP => self.key.which == TAG,
                MOUSE_DOWN | MOUSE_UP => self.button.which == TAG,
                _ => false,
            }
        }
    }
    pub(crate) fn change(&self, watching: bool) -> Option<Change> {
        // SAFETY: SDL fills the corresponding event variant, with
        // attachment IDs at the same offset for all gamepad events.
        unsafe {
            Some(match self.kind() {
                ADDED => Change::Added,
                REMOVED => Change::Remove(self.pad.which),
                REMAPPED | STEAM_HANDLE_UPDATED => Change::Remap(self.pad.which),
                AXIS => Change::Axis(self.axis.which, self.axis.axis, self.axis.value),
                PAD_DOWN | PAD_UP => Change::Button(
                    self.pad.which,
                    self.pad.button,
                    if watching {
                        self.pad.down != 0
                    } else {
                        self.kind() == PAD_DOWN
                    },
                ),
                FOCUS_GAINED | FOCUS_LOST => {
                    Change::Focus(self.window.id, self.kind() == FOCUS_GAINED)
                }
                MOTION if self.motion.which != TAG => Change::Moved(
                    self.motion.window,
                    self.motion.x as i32,
                    self.motion.y as i32,
                ),
                _ => return None,
            })
        }
    }
    pub(crate) fn on_device(&self, id: u32) -> bool {
        // SAFETY: only examine the ID of an axis or button transition.
        matches!(self.kind(), AXIS | PAD_DOWN | PAD_UP) && unsafe { self.pad.which == id }
    }
    pub(super) fn push(&mut self) -> bool {
        // SAFETY: SDL copies the complete event into its queue.
        unsafe { SDL_PushEvent(self) }
    }
}

#[cfg(feature = "module-tests")]
/// C may supply a single SDL_KeyboardEvent without the remainder of
/// SDL_Event. Limit the borrow to the declared event structure.
pub(crate) unsafe fn key_source(raw: *const c_void) -> (u32, bool, bool) {
    // SAFETY: the caller keeps the keyboard event alive through the read.
    let key = unsafe { &*raw.cast::<Keyboard>() };
    (key.scan, key.which == TAG, key.header.kind == KEY_DOWN)
}
pub(crate) unsafe fn button_source(raw: *const c_void) -> (bool, bool) {
    // SAFETY: the caller passes a live SDL_MouseButtonEvent.
    let button = unsafe { &*raw.cast::<MouseButton>() };
    (button.which == TAG, button.down != 0)
}

pub(crate) fn key(window: u32, scan: u32, down: bool) -> bool {
    let mut e = Event { space: [0; 16] };
    e.header.kind = if down { KEY_DOWN } else { KEY_UP };
    e.key.window = window;
    e.key.which = TAG;
    e.key.scan = scan;
    e.key.down = down.into();
    // SAFETY: the generator supplies one physical scan code.
    e.key.key = unsafe { SDL_GetKeyFromScancode(scan, 0, true) };
    e.push()
}
pub(crate) fn click(window: u32, (x, y): (i32, i32), down: bool) -> bool {
    let mut e = Event { space: [0; 16] };
    e.header.kind = if down { MOUSE_DOWN } else { MOUSE_UP };
    e.button.window = window;
    e.button.which = TAG;
    e.button.down = down.into();
    e.button.button = 1;
    e.button.clicks = 1;
    e.button.x = x as f32;
    e.button.y = y as f32;
    e.push()
}
pub(crate) unsafe fn motion(window: *mut c_void, id: u32, (x, y): (i32, i32), old: (i32, i32)) {
    // SAFETY: the active adapter borrows its window from the current host.
    unsafe { SDL_WarpMouseInWindow(window, x as f32, y as f32) }
    let mut e = Event { space: [0; 16] };
    e.header.kind = MOTION;
    e.motion.window = id;
    e.motion.which = TAG;
    e.motion.x = x as f32;
    e.motion.y = y as f32;
    e.motion.xrel = x as f32 - old.0 as f32;
    e.motion.yrel = y as f32 - old.1 as f32;
    e.push();
}
