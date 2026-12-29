//! Explicit diagnostic runs own their input and output schedules. The
//! ordinary player never reads environment variables during play.
use super::{exit, input_ffi};
use crate::{
    exclusive::State,
    sdl_ffi::events,
    session::schedule::{Event, Schedule},
};
use alloc::{ffi::CString, vec::Vec};
use core::{
    ffi::{CStr, c_char},
    sync::atomic::{AtomicBool, AtomicU32, Ordering::Relaxed},
};

struct Probe {
    menu: Schedule,
    play: Schedule,
    shots: Vec<u32>,
    abort: bool,
    window: bool,
    menus: bool,
    dir: CString,
    snap: u32,
    interval: u32,
}

static TRACING: AtomicBool = AtomicBool::new(false);
static DEADLINE: AtomicU32 = AtomicU32::new(0);
static DRIVER: State<Option<Probe>> = State::new(None);

fn with<T>(f: impl FnOnce(&mut Probe) -> T) -> T {
    DRIVER
        .try_with(|q| f(q.as_mut().expect("probe launch")))
        .expect("nested probe access")
}

pub(super) fn deadline() -> u32 {
    DEADLINE.load(Relaxed)
}
pub(crate) fn tracing() -> bool {
    TRACING.load(Relaxed)
}
pub(super) fn window() -> bool {
    tracing() && with(|q| q.window)
}
pub(super) fn menus() -> bool {
    tracing() && with(|q| q.menus)
}
pub(super) fn capturing() -> bool {
    tracing() && with(|q| q.interval != 0)
}
pub(crate) fn abort_pause() -> bool {
    tracing() && with(|q| q.abort)
}

unsafe extern "C" {
    fn getenv(key: *const c_char) -> *const c_char;

}

fn read(key: &'static CStr) -> Option<CString> {
    // SAFETY: single-threaded startup. Copy before any other environment query.
    unsafe {
        let p = getenv(key.as_ptr());
        (!p.is_null()).then(|| CString::from(CStr::from_ptr(p)))
    }
}
fn number(key: &'static CStr, default: u32) -> u32 {
    read(key)
        .and_then(|v| v.to_str().ok()?.parse().ok())
        .unwrap_or(default)
}
pub(super) fn forced() -> bool {
    read(c"FC_RECORD").as_deref() == Some(c"1")
}

fn schedule(key: &'static CStr, samples: bool) -> Option<Schedule> {
    let Some(s) = read(key) else {
        return Some(Schedule::default());
    };
    Schedule::parse(s.to_str().ok()?, samples)
}

pub(super) fn configure(playback: bool) -> Option<CString> {
    let dir = read(c"FC_RUN").or_else(|| playback.then(|| CString::from(c".")))?;
    let shots = read(c"FC_SHOTS")
        .map(|list| {
            list.to_bytes()
                .split(|b| *b == b',')
                .filter_map(|s| core::str::from_utf8(s).ok()?.parse().ok())
                .collect()
        })
        .unwrap_or_default();
    let config = Probe {
        menu: schedule(c"KEYS", false)?,
        play: schedule(c"REPLAY", true)?,
        shots,
        abort: read(c"PAUSE").as_deref() == Some(c"abort"),
        window: read(c"WINDOW_PROBE").is_some(),
        menus: read(c"MENU_TEST").is_some(),
        dir: dir.clone(),
        snap: 0,
        interval: number(c"SNAP", 0),
    };
    let stop = if playback {
        4 * 3_600_000
    } else {
        number(c"STOP", 5500)
    };
    DEADLINE.store(stop, Relaxed);
    DRIVER.try_with(|d| *d = Some(config)).unwrap();
    TRACING.store(true, Relaxed);
    Some(dir)
}

/// The launch directory never changes after configuration and lives
/// through the final report. No borrow of the scheduler crosses a callback.
pub(super) fn dir() -> *const c_char {
    if !tracing() {
        return core::ptr::null();
    }
    with(|q| q.dir.as_ptr())
}

pub(super) fn selected(tick: u32) -> bool {
    tracing() && with(|q| q.shots.contains(&tick))
}
pub(super) fn capture(now: u32) -> bool {
    capturing()
        && with(|q| {
            if now < q.snap {
                return false;
            }
            q.snap = now.wrapping_add(q.interval);
            true
        })
}

static POINTER: State<(f32, f32)> = State::new((0., 0.));

pub(crate) fn inject(e: Event) {
    let Event {
        key, state, scan, ..
    } = e;
    if !window() && key <= 0x100 {
        match key {
            0x100 => input_ffi::fc_pointer_event(0x200, state as i32, scan as i32),
            1 => {
                let (x, y) = input_ffi::position();
                input_ffi::fc_pointer_event(if state != 0 { 0x201 } else { 0x202 }, x, y);
            }
            _ => input_ffi::fc_keyboard_event(key, state as i32),
        }
        return;
    }
    // SDL_PushEvent can invoke a filter. Do not hold the pointer gate.
    let mut position = POINTER.try_with(|p| *p).unwrap();
    if let Err(code) = events::probe::push(e, &mut position) {
        // SAFETY: malformed commands and a rejected queue terminate a probe.
        unsafe { exit(code) }
    }
    POINTER.try_with(|p| *p = position).unwrap();
}

pub(super) fn drive(now: u32) {
    while let Some(e) = with(|q| q.menu.due(now)) {
        crate::log!("event ms={now} VK={:02x} state={}", e.key, e.state);
        inject(e);
    }
}

pub(crate) fn replay(n: u32) {
    while let Some(e) = with(|q| q.play.due(n)) {
        if e.at != n {
            unsafe { exit(64) }
        }
        crate::log!(
            "key sample={n} ms={} vk={:x} down={}",
            super::elapsed(),
            e.key,
            e.state
        );
        inject(e);
    }
}
