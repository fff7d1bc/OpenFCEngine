//! Playback child on the screen thread. Input callbacks can run inside
//! presentation, so retain addresses, never state borrows, over a host call.
use super::{
    Timeline, drift_at, last,
    local::{self, current},
    playback::{self, Visit},
    process::{self, ENDED, FAILED, INCOMPATIBLE, MISSING, NO_PICTURE, STOPPED},
};
use crate::{
    console,
    input::scan::Scan,
    profile::progress,
    replay::catalogue::Entry,
    sdl_ffi::{
        callbacks,
        events::{self, Event},
        runtime::SDL_getenv,
    },
    stock,
};
use core::{
    ffi::{CStr, c_char, c_void},
    ptr,
    sync::atomic::Ordering,
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_mission_problem(archive: *const c_char) -> *const c_char;
    #[cfg(feature = "module-tests")]
    fn fc_file_identity(path: *const c_char, out: *mut u8) -> i32;
    #[cfg(not(feature = "module-tests"))]
    fn SDL_GetKeyboardFocus() -> *mut c_void;
}

pub(crate) fn watching() -> bool {
    !current().is_null()
}

pub(super) use crate::input_ffi::closing;

pub(super) fn owner_closed() -> bool {
    let s = current();
    // SAFETY: the OS view and its owner handle live until process exit.
    !s.is_null() && unsafe { process::owner_closed(s) }
}

/// Build the seek rail locally. Stream probing can call the host, so
/// publish only a completed index, with no pointer escaping to the reader.
#[cfg(not(feature = "module-tests"))]
pub(crate) fn load_index(read: impl FnOnce(&mut Timeline) -> bool) -> bool {
    let (ticks, duration) = local::with(|s| (s.index.ticks, s.index.duration));
    let mut index = Timeline {
        ticks,
        duration,
        ..local::EMPTY
    };
    if !read(&mut index) {
        return false;
    }
    local::with(|s| s.index = index);
    true
}

#[cfg(feature = "module-tests")]
#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_test_watching"))]
extern "C" fn fc_watching() -> i32 {
    watching().into()
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_watch_custom_bytes() -> u32 {
    let s = current();
    // SAFETY: the details are initialized before publishing the child.
    if s.is_null() {
        0
    } else {
        unsafe { (*s).payload.details.custom_bytes }
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_watch_stopping() -> i32 {
    (local::with(|s| s.stopping) || (watching() && closing())).into()
}

pub(super) fn take_destination(payload: &mut playback::Shared) {
    if let Some((speed, destination)) = payload.request.decode(&payload.details) {
        local::change(|p| {
            p.speed = speed;
            p.destination = destination;
        });
    }
    payload.request.inspect = 0;
    payload.request.back = 0;
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_watch_open(token: *const c_char) -> *mut c_void {
    // SAFETY: startup passes a terminated token, or null. A successful
    // receive pins the mapping and transfers the open file to the reader.
    let Some((view, file)) = (unsafe { process::receive(token) }) else {
        return ptr::null_mut();
    };
    local::install(view.as_ptr());
    // SAFETY: read and copy the cache setting before calling any service.
    let enabled = unsafe {
        let cache = SDL_getenv(c"OPENFC_REPLAY_CACHE".as_ptr());
        cache.is_null() || CStr::from_ptr(cache) != c"0"
    };
    // SAFETY: the child owns the payload until it exits. Cancellation
    // remains a separate atomic word in the pinned mapping.
    let payload = unsafe { &mut (*view.as_ptr()).payload };
    local::with(|s| {
        s.index = Timeline {
            duration: payload.details.elapsed,
            ticks: payload.details.ticks,
            ..local::EMPTY
        };
        s.recent.enabled = enabled.into();
    });
    take_destination(payload);
    let target = local::control().destination.point.tick;
    playback::silence(target != 0);
    // SAFETY: native admission checked termination before opening the file.
    let archive = unsafe { &view.as_ref().entry.archive };
    let name = CStr::from_bytes_until_nul(archive)
        .unwrap()
        .to_string_lossy();
    console::report(format_args!("viewer visit archive={name} target={target}"));
    file.as_ptr()
}

/// Validate the launch a second time against the recording itself. The
/// slot may refer to a different file by the time the child opens it.
fn agrees(entry: &Entry, archive: &CStr, sha: &CStr, tagged: i32, p: &progress::Progress) -> bool {
    let mode = p[progress::MODE];
    let slot = p[if mode != 0 {
        progress::MISSION
    } else {
        progress::PA
    }];
    stock::archive(mode != 0, slot, false) == Some(archive)
        && CStr::from_bytes_until_nul(&entry.sha) == Ok(sha)
        && CStr::from_bytes_until_nul(&entry.archive) == Ok(archive)
        && entry.custom == tagged as u32
        && entry.mode == u32::from(mode)
        && entry.slot == u32::from(slot)
        && entry.players == u32::from(p[progress::PLAYERS])
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_watch_validate(
    archive: *const c_char,
    sha: *const c_char,
    tagged: i32,
    progress: *const progress::Progress,
) -> i32 {
    let s = current();
    if s.is_null() {
        return 0;
    }
    // SAFETY: startup decoded the two terminated fields and the entire
    // progress record. Only this process writes its result before exit.
    let (archive, sha, p) = unsafe { (CStr::from_ptr(archive), CStr::from_ptr(sha), &*progress) };
    let result = unsafe { &(*s).result };
    result.store(INCOMPATIBLE, Ordering::SeqCst);
    if !agrees(unsafe { &(*s).entry }, archive, sha, tagged, p) {
        return 0;
    }
    // Preserve this failure reason until polling begins. Custom missions
    // go through the ordinary Mp resolver, including old in-place maps.
    result.store(MISSING, Ordering::SeqCst);
    if archive.to_bytes() == progress::ASSAULT[progress::CUSTOM].as_bytes() {
        return 1;
    }
    let mut path = [0u8; 64];
    let name = archive.to_bytes_with_nul();
    path[..9].copy_from_slice(b"missions/");
    path[9..9 + name.len()].copy_from_slice(name);
    let mut actual = [0; 65];
    // SAFETY: agrees bounded the selected archive to the hardcoded slot
    // names. The host writes at most 64 hexadecimal digits and NUL.
    #[cfg(not(feature = "module-tests"))]
    let valid = crate::stock_ffi::mission_problem(archive).is_none();
    #[cfg(feature = "module-tests")]
    let valid = unsafe { fc_mission_problem(archive.as_ptr()).is_null() };
    #[cfg(feature = "module-tests")]
    let found =
        valid && unsafe { fc_file_identity(path.as_ptr().cast(), actual.as_mut_ptr()) != 0 };
    #[cfg(not(feature = "module-tests"))]
    let found = valid
        && crate::stock_ffi::launch::identity(
            CStr::from_bytes_until_nul(&path).unwrap(),
            &mut actual,
        );
    (found && CStr::from_bytes_until_nul(&actual) == Ok(sha)).into()
}

#[cfg(not(feature = "module-tests"))]
fn controller_active() -> bool {
    // SAFETY: read the current keyboard focus on the screen thread.
    crate::input_ffi::pad::enabled()
        && unsafe { SDL_GetKeyboardFocus() == crate::sdl_ffi::window::current() }
}
#[cfg(feature = "module-tests")]
fn controller_active() -> bool {
    true
}

/// Consume live input without editing a recorded command or entering the
/// gameplay pause menu. Escape and F8 carry a distinct request.
pub(super) unsafe extern "C" fn input(event: *const Event) -> i32 {
    // SAFETY: the desktop dispatches a single SDL event for this call.
    let event = unsafe { &*event };
    const PAUSE: Scan = Scan(72);
    let request = match event.kind() {
        events::KEY_DOWN => event.key_press().and_then(|(key, mods, repeat)| {
            (!repeat
                && !mods.modified()
                && matches!(key, Scan::ESCAPE | Scan::SPACE | PAUSE | Scan::F8))
            .then_some((key == Scan::ESCAPE, key == Scan::F8))
        }),
        events::PAD_DOWN => (controller_active() && event.pad_press() == Some(events::START))
            .then_some((true, false)),
        events::MOUSE_DOWN => event
            .mouse_button()
            .and_then(|(button, _, _)| matches!(button, 1 | 3).then_some((false, false))),
        events::MOUSE_UP | events::MOTION | events::WHEEL | events::KEY_UP => None,
        _ => return 0,
    };
    if let Some((escape, mark)) = request {
        local::change(|p| p.request_pause(escape, mark));
    }
    1
}

fn visit() -> Option<Visit> {
    let s = current();
    if s.is_null()
        || !local::with(|c| {
            if c.stopping || c.active {
                return false;
            }
            c.active = true;
            true
        })
    {
        return None;
    }
    // SAFETY: only one visit can edit the pinned message or decode a
    // picture at a time. Input and cancellation use neither.
    Some(Visit {
        shared: unsafe { &raw mut (*s).payload },
    })
}

impl Drop for Visit {
    fn drop(&mut self) {
        local::with(|s| s.active = false);
    }
}

pub(super) fn discard() {
    local::cache(|cache| cache.discard());
}

fn leave(result: i32) -> bool {
    discard();
    // SAFETY: active visits have a mapped payload until child shutdown.
    local::with(|s| s.stopping = true);
    let count = unsafe {
        (*current()).result.store(result, Ordering::SeqCst);
        (*current()).payload.edits.count
    };
    console::report(format_args!("viewer leaving result={result} marks={count}"));
    true
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_test_watch_drift"))]
pub(crate) extern "C" fn drift(tick: u32) {
    let s = current();
    if !s.is_null() {
        // SAFETY: the reader records a divergence between input steps.
        drift_at(unsafe { &mut (*s).payload.edits }, tick)
    }
}

#[cfg(feature = "module-tests")]
pub(super) fn pause(head: u32, reached: bool) -> bool {
    visit().is_some_and(|visit| visit.pause(head, reached)) && leave(STOPPED)
}

pub(super) fn poll(tick: u32) -> bool {
    let Some(visit) = visit() else { return false };
    // SAFETY: the first successful poll confirms that custom map setup
    // completed. Never replace a more precise failure before this point.
    let result = unsafe { &(*current()).result };
    if !local::with(|s| core::mem::replace(&mut s.started, true)) {
        result.store(FAILED, Ordering::SeqCst);
        callbacks::opening(Some(input));
    }
    if local::with(|s| s.finished) {
        return leave(result.load(Ordering::SeqCst));
    }
    if local::control().cancel || owner_closed() || closing() {
        return leave(STOPPED);
    }
    let due = local::with(|s| {
        let p = s.read();
        tick != 0 && p.pause && tick == s.history.latest() && !p.omitted
    });
    if !due {
        return false;
    }
    playback::present();
    visit.pause(tick, false) && leave(STOPPED)
}

pub(super) unsafe fn picture(tick: u32, pixels: *const u8) -> bool {
    // SAFETY: unlock has completed both cameras. The buffer remains
    // readable until this synchronous visit returns.
    tick != 0
        && visit().is_some_and(|visit| unsafe { visit.picture(tick, pixels) })
        && leave(STOPPED)
}

pub(super) fn step(tick: u32, delta: u32) -> bool {
    visit().is_some_and(|visit| visit.step(tick, delta)) && leave(STOPPED)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_watch_finish(completed: i32) {
    let Some(visit) = visit() else { return };
    discard();
    // SAFETY: these updates do not pump input. A pending rewind returns
    // STOPPED to the browser so it can start a fresh child.
    unsafe {
        let result = &(*current()).result;
        let closing = closing();
        if completed != 0 {
            local::with(|s| s.finished = true);
            let mut status = if local::control().destination.in_progress() {
                NO_PICTURE
            } else {
                ENDED
            };
            if !closing && last(&mut (*visit.shared).request) {
                status = STOPPED;
            }
            result.store(status, Ordering::SeqCst);
        } else if closing {
            result.store(STOPPED, Ordering::SeqCst);
        }
    }
}

#[cfg(not(feature = "module-tests"))]
fn exit_if(stopped: bool) {
    if stopped {
        // All visit borrows have ended before player shutdown.
        crate::app::terminate(0)
    }
}
#[cfg(not(feature = "module-tests"))]
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_watch_poll(tick: u32) {
    exit_if(poll(tick))
}
#[cfg(not(feature = "module-tests"))]
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_watch_step(tick: u32, delta: u32) {
    exit_if(step(tick, delta))
}
#[cfg(not(feature = "module-tests"))]
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_watch_picture(tick: u32, pixels: *const u8) {
    exit_if(unsafe { picture(tick, pixels) })
}
