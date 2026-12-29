//! C fixtures supply just the callback under test. No host session, live
//! recording, or event loop is needed for an individual simulation rule.
use crate::input_ffi::session::InputVisit;
use core::ffi::{CStr, c_char};

unsafe extern "C" {
    fn fc_visit_archive(name: *const c_char);
    fn fc_session_load_failure();
    fn fc_session_seed(seed: u32) -> u32;
    fn fc_session_request_exit(requested: u32) -> u32;
    fn fc_replay_map_clock(live: u32) -> u32;
    fn fc_session_sample_input() -> InputVisit;
    fn fc_current_input() -> InputVisit;
    fn fc_record_input() -> i32;
    fn fc_pause_view() -> i32;
    fn fc_assist_command(command: u32) -> i32;
    fn fc_replay_load() -> i32;
}

// SAFETY: all hooks are synchronous on the test thread. The two visit
// snapshots contain values only. The archive is a static game identifier.
pub(crate) fn archive(name: &'static CStr) {
    unsafe { fc_visit_archive(name.as_ptr()) }
}
pub(crate) fn cancel_launch(_: crate::records::Records<'_>) {
    // SAFETY: the fixture owns the menu records and the failure callback.
    unsafe { fc_session_load_failure() }
}
pub(crate) fn seed(seed: u32) -> u32 {
    unsafe { fc_session_seed(seed) }
}
pub(crate) fn request_exit(code: u32) -> u32 {
    unsafe { fc_session_request_exit(code) }
}
pub(crate) fn map_clock(live: u32) -> u32 {
    unsafe { fc_replay_map_clock(live) }
}
pub(crate) fn sample() -> InputVisit {
    unsafe { fc_session_sample_input() }
}
pub(crate) fn current() -> InputVisit {
    unsafe { fc_current_input() }
}
pub(crate) fn publish() -> bool {
    unsafe { fc_record_input() != 0 }
}
pub(crate) fn pause() -> bool {
    unsafe { fc_pause_view() != 0 }
}
pub(crate) fn assist(id: u32) -> bool {
    unsafe { fc_assist_command(id) != 0 }
}
pub(crate) fn replay_load() -> bool {
    unsafe { fc_replay_load() != 0 }
}

pub(crate) fn timed_replay() -> bool {
    note_clock();
    false
}

macro_rules! notify {
    ($($name:ident => $hook:ident($($arg:ident),*)),* $(,)?) => {
        $(pub(crate) fn $name($($arg:u32),*) {
            unsafe extern "C"{ fn $hook($($arg:u32),*); }
            // SAFETY: a fixture hook receives no borrowed state.
            unsafe { $hook($($arg),*) }
        })*
    }
}

notify! {
    start => fc_session_start(),
    tick => fc_session_tick(),
    note_clock => fc_session_clock(),
    track_phase => fc_session_phase(),
    scoreboard => fc_session_pa_result(),
    check_format => fc_session_check_pixel_format(),
    menu => fc_session_return_to_menu(),
    help => fc_session_help(event),
    loading_bar => fc_session_loading_bar(value),
    result => fc_session_mission_result(),
    mark => fc_mark_input(),
    window_close => fc_session_window_close(),
    pump => fc_session_pump(),
    bookmark => fc_record_bookmark(),
}
