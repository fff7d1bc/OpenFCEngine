//! The event filter runs on the window thread. A setup callback may
//! start a nested pump, so each phase releases the keyboard first.
use super::with;
use crate::input::{
    desktop::Desktop,
    edges::{Key, Shortcut},
};
#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_frontend_key(scan: i32, down: i32, modifiers: u16) -> i32;
}

pub(super) fn key(key: Key, binding: u8) -> i32 {
    let report = key.scan == super::pad::report_key();
    let live = super::session::current().live_play();
    match with(|d| d.reserve(key)) {
        Shortcut::Consume => return 1,
        Shortcut::PassToScreen => return 0,
        Shortcut::ReservedTab => {
            crate::log!("input reserved Alt+Tab");
            return 1;
        }
        Shortcut::Continue => {}
    }
    if binding != 0 {
        let held = with(|d| d.bits(binding) & 0x80);
        if super::pad::shared_release(key.scan, key.from_pad, key.down, held != 0) {
            return 1;
        }
    }
    if report && super::focus::report(key.down) {
        return 1;
    }
    with(|d| d.bind(key, live));
    // SAFETY: the synthetic host consumes primitive key values.
    #[cfg(feature = "module-tests")]
    let handled =
        unsafe { fc_frontend_key(key.scan.0 as i32, key.down.into(), key.modifiers.0 as u16) != 0 };
    #[cfg(not(feature = "module-tests"))]
    let handled = crate::mainmenu_ffi::key(key.scan, key.down, key.modifiers);
    if !handled {
        return 0;
    }
    with(|d| d.setup_arrow(key));
    1
}

pub(super) fn clear(visit: u32) {
    let (held, remaining) = with(Desktop::lose_focus);
    crate::log!(
        "input focus lost, cleared controls held={} remaining={} visit={}",
        held,
        remaining,
        visit
    );
}
pub(super) fn begin(live: bool, visit: u32, sample: u32) {
    if with(|d| d.before_sample(live)) {
        crate::log!("input quick pause id={} sample={}", visit, sample);
    }
}
pub(super) fn end() {
    with(Desktop::after_sample);
}
