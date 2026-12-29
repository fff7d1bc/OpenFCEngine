//! SDL device handles, subsystem references, and event-watch ownership.
//! The asynchronous watch never borrows the active controller or window.
//! Only values are exchanged with the desktop thread.
use super::{
    events::{Event, SDL_AddEventWatch, SDL_RemoveEventWatch, controller::*},
    runtime::*,
};
use crate::{
    exclusive::State,
    input::controller::{
        monitor::display_name,
        routing::{BUTTON_COUNT, Sample, Watch},
    },
};
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::{self, NonNull},
};

type Handle = *mut c_void;
const GAMEPAD: u32 = 0x2000;
unsafe extern "C" {
    fn SDL_UpdateGamepads();
    fn SDL_GetGamepads(count: *mut i32) -> *mut u32;
    fn SDL_OpenGamepad(instance: u32) -> Handle;
    fn SDL_CloseGamepad(device: Handle);
    fn SDL_GetGamepadFromID(id: u32) -> Handle;
    fn SDL_GamepadConnected(device: Handle) -> bool;
    fn SDL_GetGamepadID(device: Handle) -> u32;
    fn SDL_GetGamepadType(device: Handle) -> i32;
    fn SDL_GetGamepadName(device: Handle) -> *const c_char;
    fn SDL_GetGamepadAxis(device: Handle, axis: i32) -> i16;
    fn SDL_GetGamepadButton(device: Handle, button: i32) -> bool;
    fn SDL_LockJoysticks();
    fn SDL_UnlockJoysticks();
}

/// On Proton a WGI callback can wait on the joystick lock during
/// XInput enumeration. Preserve explicit user and driver overrides.
#[cfg(windows)]
pub(crate) fn prepare_drivers() -> bool {
    unsafe extern "system" {
        fn GetModuleHandleW(name: *const u16) -> Handle;
        fn GetProcAddress(
            module: Handle,
            symbol: *const c_char,
        ) -> Option<unsafe extern "system" fn()>;
    }
    let ntdll = b"ntdll.dll\0".map(u16::from);
    // SAFETY: query only a loaded module. No pointer is called or kept.
    unsafe {
        let module = GetModuleHandleW(ntdll.as_ptr());
        let wine =
            !module.is_null() && GetProcAddress(module, c"wine_get_version".as_ptr()).is_some();
        if wine {
            SDL_SetHintWithPriority(c"SDL_JOYSTICK_WGI".as_ptr(), c"0".as_ptr(), 0);
        }
        wine
    }
}
pub(crate) fn requested() -> bool {
    // SAFETY: read the SDL environment synchronously during adapter startup.
    unsafe {
        let value = SDL_getenv(c"OPENFC_CONTROLLER".as_ptr());
        !value.is_null() && CStr::from_ptr(value) == c"1"
    }
}

pub(crate) struct Subsystem;
impl Subsystem {
    pub fn acquire() -> Option<Self> {
        // SAFETY: one reference per independent owner on the SDL main thread.
        if unsafe { SDL_InitSubSystem(GAMEPAD) } {
            Some(Self)
        } else {
            None
        }
    }
}
impl Drop for Subsystem {
    fn drop(&mut self) {
        // SAFETY: owners close all handles and the watcher before this field.
        unsafe { SDL_QuitSubSystem(GAMEPAD) }
    }
}
pub(crate) fn update() {
    // SAFETY: callers own a live subsystem reference on the event thread.
    unsafe { SDL_UpdateGamepads() }
}
pub(crate) fn enumerate<T>(visit: impl FnOnce(&[u32]) -> T) -> T {
    let mut count = 0;
    // SAFETY: SDL allocates the list for the reported number of IDs.
    let ids = unsafe { SDL_GetGamepads(&mut count) };
    if ids.is_null() {
        return visit(&[]);
    }
    // SAFETY: the list remains owned by this visit until the callback returns.
    let answer = visit(unsafe { core::slice::from_raw_parts(ids, count.max(0) as usize) });
    // SAFETY: release exactly the allocation returned above.
    unsafe { SDL_free(ids.cast()) }
    answer
}

pub(crate) struct Controller(NonNull<c_void>);
// SAFETY: SDL permits querying and closing a gamepad on any thread.
// Ownership is unique even if SDL shares a handle between two opens.
unsafe impl Send for Controller {}
impl Controller {
    pub(crate) fn still_connected(id: u32) -> bool {
        // SAFETY: this is a borrowed lookup, valid until the next event pump.
        unsafe {
            let handle = SDL_GetGamepadFromID(id);
            !handle.is_null() && SDL_GamepadConnected(handle)
        }
    }
    pub fn open(id: u32) -> Option<Self> {
        // SAFETY: the subsystem is live. A stale ID may fail or disconnect
        // during open. In the latter case Drop returns the new reference.
        let device = Self(NonNull::new(unsafe { SDL_OpenGamepad(id) })?);
        device.connected().then_some(device)
    }
    pub fn select(id: u32) -> Option<Self> {
        if id != 0 {
            Self::open(id)
        } else {
            enumerate(|ids| ids.iter().copied().find_map(Self::open))
        }
    }
    // SAFETY: the methods below use a counted handle until Drop.
    pub fn connected(&self) -> bool {
        unsafe { SDL_GamepadConnected(self.0.as_ptr()) }
    }
    pub fn id(&self) -> u32 {
        unsafe { SDL_GetGamepadID(self.0.as_ptr()) }
    }
    pub fn kind(&self) -> i32 {
        unsafe { SDL_GetGamepadType(self.0.as_ptr()) }
    }
    pub fn name(&self) -> [u8; 32] {
        // SAFETY: consume the SDL string before any subsequent device query.
        unsafe {
            let name = SDL_GetGamepadName(self.0.as_ptr());
            display_name(if name.is_null() {
                b""
            } else {
                CStr::from_ptr(name).to_bytes()
            })
        }
    }
    pub fn start(&self) -> bool {
        unsafe { SDL_GetGamepadButton(self.0.as_ptr(), 6) }
    }
    fn axes(&self) -> [i16; 6] {
        core::array::from_fn(|i| unsafe { SDL_GetGamepadAxis(self.0.as_ptr(), i as i32) })
    }
    fn buttons(&self) -> u32 {
        let mut buttons = 0;
        for i in 0..BUTTON_COUNT {
            if unsafe { SDL_GetGamepadButton(self.0.as_ptr(), i.into()) } {
                buttons |= 1 << i
            }
        }
        buttons
    }
    pub fn sample(&self) -> Sample {
        Sample {
            axes: self.axes(),
            buttons: self.buttons(),
        }
    }
    pub fn preview(&self) -> Sample {
        Sample {
            buttons: self.buttons(),
            axes: self.axes(),
        }
    }
    pub fn seed(&self) {
        // SAFETY: a release delivered while reading a fresh attachment
        // must never be overwritten by this sample. SDL dispatch may enter
        // watch, so the joystick lock is always acquired first.
        unsafe { SDL_LockJoysticks() }
        let sample = self.sample();
        inbox(|w| w.sample = sample);
        // SAFETY: no mutable mailbox borrow remains while SDL resumes.
        unsafe { SDL_UnlockJoysticks() }
    }
}
impl Drop for Controller {
    fn drop(&mut self) {
        // SAFETY: consume the reference obtained by this successful open.
        unsafe { SDL_CloseGamepad(self.0.as_ptr()) }
    }
}

static INBOX: State<Option<Watch>> = State::new(None);
/// Hold this only to copy or update a few fields. No SDL calls,
/// callbacks, other locks or allocation inside a visit.
pub(crate) fn inbox<T>(mut visit: impl FnMut(&mut Watch) -> T) -> T {
    loop {
        if let Some(result) = INBOX.try_with(|w| visit(w.get_or_insert_default())) {
            return result;
        }
        core::hint::spin_loop();
    }
}

unsafe extern "C" fn watch(_: Handle, event: *mut Event) -> bool {
    // SAFETY: the event is borrowed synchronously for this callback.
    if let Some(change) = unsafe { (*event).change(true) } {
        inbox(|w| w.observe(change))
    }
    true
}
pub(crate) fn listen() -> bool {
    // SAFETY: watch uses no context and all state has static duration.
    unsafe { SDL_AddEventWatch(watch, ptr::null_mut()) }
}
pub(crate) fn unlisten() {
    // SAFETY: use exactly the callback and context installed above.
    unsafe { SDL_RemoveEventWatch(watch, ptr::null_mut()) }
}

pub(crate) fn discard_presses() {
    unsafe extern "C" fn keep(_: Handle, event: *mut Event) -> bool {
        // SAFETY: filter callbacks borrow a single queued event.
        !unsafe { (*event).sent_press() }
    }
    // SAFETY: the callback filters only tagged presses and keeps releases.
    unsafe { SDL_FilterEvents(keep, ptr::null_mut()) }
}
pub(crate) fn discard_sampled(mut device: u32) {
    unsafe extern "C" fn keep(context: Handle, event: *mut Event) -> bool {
        // SAFETY: both the event and ID live through this synchronous visit.
        unsafe { !(*event).on_device(*context.cast::<u32>()) }
    }
    // SAFETY: SDL_FilterEvents has returned before the local ID expires.
    unsafe { SDL_FilterEvents(keep, ptr::from_mut(&mut device).cast()) }
}
