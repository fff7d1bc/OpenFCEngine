//! SDL can invoke an event watch from another thread. Only latch intent
//! there. The game thread clears controls, timing and pending shortcuts.
use super::{edges, pad, session, with};
use crate::{
    input::edges::Key,
    sdl_ffi::{
        callbacks,
        events::{self, Event},
        window,
    },
};
use core::{
    ffi::c_void,
    ptr,
    sync::atomic::{AtomicBool, Ordering},
};

static LOST: AtomicBool = AtomicBool::new(false);
static CLOSE: AtomicBool = AtomicBool::new(false);

#[cfg_attr(feature = "module-tests", unsafe(export_name = "probe_watch_focus"))]
unsafe extern "C" fn watch(_context: *mut c_void, raw: *mut Event) -> bool {
    // SAFETY: SDL owns the complete event during this watch.
    let event = unsafe { &*raw };
    if window::owns(event) {
        match event.kind() {
            events::FOCUS_LOST => LOST.store(true, Ordering::Release),
            events::QUIT | events::CLOSE => CLOSE.store(true, Ordering::Release),
            _ => {}
        }
    }
    true
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_input_start() {
    // SAFETY: no borrowed callback data. Registration lasts until shutdown.
    unsafe { events::SDL_AddEventWatch(watch, ptr::null_mut()) };
    #[cfg(not(feature = "module-tests"))]
    callbacks::filter();
    #[cfg(feature = "module-tests")]
    callbacks::filter(host_input);
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_input_stop() {
    // SAFETY: remove precisely the watch installed by the window owner.
    unsafe { events::SDL_RemoveEventWatch(watch, ptr::null_mut()) };
}

pub(crate) fn closing() -> bool {
    CLOSE.load(Ordering::Acquire)
}
#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "real_window_close_requested")
)]
#[cfg(feature = "module-tests")]
extern "C" fn fc_window_close_requested() -> i32 {
    closing().into()
}

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_test_timing_break();
    fn fc_test_input_blur();
    fn fc_test_input_cancel();
    fn fc_test_input_report(down: i32, playing: i32) -> i32;
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn probe_input_pending() -> i32 {
    LOST.load(Ordering::Acquire).into()
}

#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "probe_release_unfocused")
)]
pub(super) extern "C" fn release() {
    if !LOST.swap(false, Ordering::AcqRel) {
        return;
    }
    // An entire loss and return may fit between two frames. Exclude that
    // interval even if the next frame already sees focus again.
    #[cfg(not(feature = "module-tests"))]
    {
        crate::session_ffi::fc_timing_break();
        crate::mainmenu_ffi::blur();
        crate::report_ffi::cancel();
    }
    #[cfg(feature = "module-tests")]
    // SAFETY: the desktop fixtures observe the three shared services.
    unsafe {
        fc_test_timing_break();
        fc_test_input_blur();
        fc_test_input_cancel();
    }
    let visit = session::current();
    edges::clear(if visit.active { visit.id } else { 0 });
}

pub(super) fn report(down: bool) -> bool {
    let playing = session::current().local_play() && !LOST.load(Ordering::Acquire);
    #[cfg(not(feature = "module-tests"))]
    {
        crate::report_ffi::key(down, playing)
    }
    #[cfg(feature = "module-tests")]
    // SAFETY: the host fixture observes both eligibility and the key edge.
    unsafe {
        fc_test_input_report(down.into(), playing.into()) != 0
    }
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "probe_host_input"))]
pub(crate) unsafe extern "C" fn host_input(raw: *const Event, binding: i32) -> i32 {
    // SAFETY: the screen filter borrows one live event during delivery.
    let event = unsafe { &*raw };
    if event.is_window() {
        // Modal loops can consume lost focus. In a normal queue replay
        // each transition in order, even a second loss after this gain.
        if window::owns(event) {
            match event.kind() {
                events::FOCUS_LOST => LOST.store(true, Ordering::Release),
                events::FOCUS_GAINED => release(),
                _ => {}
            }
        }
        return 0;
    }
    if matches!(event.kind(), events::MOUSE_DOWN | events::MOUSE_UP) {
        // SAFETY: a button event starts with SDL_MouseButtonEvent.
        let (source, down) = unsafe { events::controller::button_source(raw.cast()) };
        return pad::shared_click(source, down, with(|d| d.bits(1) & 0x80 != 0)).into();
    }
    let Some((scan, modifiers, repeat)) = event.keyboard() else {
        return 0;
    };
    if crate::mixer_ffi::watching() {
        return 1;
    }
    let key = Key {
        scan,
        modifiers,
        down: event.kind() == events::KEY_DOWN,
        repeat,
        from_pad: event.controller_source(),
    };
    edges::key(key, binding as u8)
}
