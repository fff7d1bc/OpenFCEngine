//! Keep the window that received a queued event, even if focus has
//! changed since. Event watches on another thread need only its ID.
use super::{
    events::{CLOSE, Event, QUIT},
    video::SDL_GetWindowID,
};
use core::{
    ffi::c_void,
    ptr,
    sync::atomic::{AtomicPtr, AtomicU32, Ordering},
};

static WINDOW: AtomicPtr<c_void> = AtomicPtr::new(ptr::null_mut());
static ID: AtomicU32 = AtomicU32::new(0);

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_bind_game_window(window: *mut c_void) {
    // SAFETY: the owner binds a live window before installing event
    // watches, then removes the watches and unbinds before destruction.
    let id = if window.is_null() {
        0
    } else {
        unsafe { SDL_GetWindowID(window) }
    };
    WINDOW.store(window, Ordering::Release);
    ID.store(id, Ordering::Release);
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_game_window"))]
pub(crate) extern "C" fn current() -> *mut c_void {
    WINDOW.load(Ordering::Acquire)
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_game_window_id"))]
pub(crate) extern "C" fn id() -> u32 {
    ID.load(Ordering::Acquire)
}

pub(crate) fn owns(event: &Event) -> bool {
    event
        .window_id()
        .is_none_or(|target| target != 0 && target == id())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_game_event(event: *const Event) -> i32 {
    // SAFETY: the caller holds this SDL event throughout the query.
    owns(unsafe { &*event }).into()
}

type Deliver = unsafe extern "C" fn(Event);
pub(crate) type Consume = unsafe extern "C" fn(*const Event) -> i32;

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_pump_game_events"))]
pub(crate) unsafe extern "C" fn pump(deliver: Deliver, consume: Option<Consume>) {
    let mut closing = false;
    // A handler may close the window. Stop before taking another event.
    while !current().is_null() {
        let Some(mut event) = Event::poll() else {
            break;
        };
        if !owns(&event) {
            continue;
        }
        // SDL requests application quit only for the last window.
        // Closing the game must also work if another window remains.
        if event.kind() == CLOSE {
            event.set_quit()
        }
        if event.kind() == QUIT {
            if closing {
                continue;
            }
            closing = true;
        }
        // SAFETY: both callbacks remain installed for this synchronous
        // pump. The consumer may inspect the event until it returns.
        if !consume.is_some_and(|take| unsafe { take(&event) != 0 }) {
            unsafe { deliver(event) }
        }
    }
}
