//! An explicit request copies one frame. The main thread records timings
//! without allocating or waiting. Visit changes always join the writer.
mod files;
use crate::{
    exclusive::State,
    profile::settings::user_texture,
    render_ffi::presentation,
    report::{Display, Live, Request, Sample, Visit},
};
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::NonNull,
    sync::atomic::{AtomicBool, Ordering},
};
use files::{Frame, Job, Target};

unsafe extern "C" {
    fn fc_session_logs() -> *const c_char;
}

struct Writer {
    thread: NonNull<c_void>,
    target: Target,
    visit: u32,
    serial: u32,
    tick: u32,
}
// SAFETY: SDL permits waiting from another thread. Only the game thread
// takes this handle and only the single worker can publish DONE.
unsafe impl Send for Writer {}

struct Session {
    live: Live,
    writer: Option<Writer>,
}

static SESSION: State<Option<Session>> = State::new(None);
static HANDOFF: State<Option<Job>> = State::new(None);
static DONE: AtomicBool = AtomicBool::new(false);

fn session<T>(work: impl FnOnce(&mut Session) -> T) -> T {
    SESSION
        .try_with(|cell| {
            work(cell.get_or_insert_with(|| Session {
                live: Live::new(Visit::new(0, c"", c"")),
                writer: None,
            }))
        })
        .expect("recursive report update")
}

extern "C" fn write_report(_arg: *mut c_void) -> i32 {
    // Creation succeeds and the worker consumes the handoff, or creation
    // fails and the game thread reclaims the still-owned frame.
    let job = HANDOFF.try_with(Option::take).unwrap().unwrap();
    let saved = job.save();
    DONE.store(true, Ordering::Release);
    saved.into()
}

fn reap(wait: bool) {
    if !wait && !DONE.load(Ordering::Acquire) {
        return;
    }
    let Some(writer) = session(|s| s.writer.take()) else {
        return;
    };
    // SAFETY: taking the sole handle excludes a second join. The worker
    // owns the snapshot and never attempts to enter the live session.
    let saved = unsafe { crate::worker_ffi::join(writer.thread.as_ptr()) };
    DONE.store(false, Ordering::Relaxed);
    session(|s| s.live.completed(saved != 0));
    writer
        .target
        .log(writer.visit, writer.serial, writer.tick, saved != 0);
}

pub fn finish() {
    reap(true);
    SESSION.try_with(|cell| *cell = None).unwrap();
}

pub fn visit(id: u32, archive: &CStr, sha: &CStr) {
    finish();
    session(|s| s.live = Live::new(Visit::new(id, archive, sha)));
}

pub fn cancel() {
    session(|s| s.live.cancel())
}
pub fn key(down: bool, playing: bool) -> bool {
    session(|s| s.live.key(down, playing))
}
pub fn status(sticks: bool, f9: bool) -> &'static CStr {
    reap(false);
    session(|s| s.live.status(s.writer.is_some(), sticks, f9))
}

struct Capture<'a> {
    visit: u32,
    serial: u32,
    tick: u32,
    probe: Option<&'a CStr>,
    engine: &'a CStr,
    recording: Option<&'a CStr>,
}
impl Capture<'_> {
    unsafe fn start(self, px: *const u8, pitch: i32) -> Option<Writer> {
        let appearance = presentation::appearance() as u32;
        let texture = presentation::texture();
        let logs = match self.probe {
            Some(root) => root,
            None => {
                // SAFETY: the desktop owns this terminated path until shutdown.
                let path = unsafe { fc_session_logs() };
                if path.is_null() {
                    return None;
                }
                unsafe { CStr::from_ptr(path) }
            }
        };
        let target = Target::new(logs, self.probe.is_some(), self.visit, self.serial)?;
        if !user_texture(texture) {
            return None;
        }
        let snapshot = session(|s| {
            s.live
                .snapshot(self.engine, self.recording, appearance, texture)
        });
        let mut display = Display::default();
        // SAFETY: submit guarantees readable input rows. The returned copy
        // belongs only to this request, including if thread creation fails.
        let picture =
            unsafe { Frame::take(presentation::pixels::report_pixels(&mut display, px, pitch))? };
        let job = Job {
            target: target.clone(),
            snapshot,
            display,
            picture,
        };
        HANDOFF.try_with(|cell| *cell = Some(job)).unwrap();
        // SAFETY: the host applies SDL's target-specific thread entry macro.
        // On refusal SDL has not started the callback.
        let Some(thread) = NonNull::new(unsafe {
            crate::worker_ffi::start(write_report, c"report", core::ptr::null_mut())
        }) else {
            drop(HANDOFF.try_with(Option::take).unwrap());
            return None;
        };
        Some(Writer {
            thread,
            target,
            visit: self.visit,
            serial: self.serial,
            tick: self.tick,
        })
    }
}

/// A non-null Classic source with a valid pitch must cover 480 rows of
/// 640 RGB565 pixels. It is read only when a report is accepted.
pub unsafe fn submit(
    sample: Sample,
    px: *const u8,
    pitch: i32,
    probe: Option<&CStr>,
    engine: &CStr,
    recording: Option<&CStr>,
) {
    reap(false);
    let (visit, request) =
        session(|s| (s.live.visit.id, s.live.submit(sample, s.writer.is_some())));
    if request == Request::None {
        return;
    }
    // A replay bookmark records the player's action even if the previous
    // report is still being written.
    if recording.is_some() {
        crate::lifecycle::bookmark()
    }
    let tick = sample.tick;
    let Request::Save(serial) = request else {
        crate::log!("live-report skipped busy id={visit} tick={tick}");
        return;
    };
    let capture = Capture {
        visit,
        serial,
        tick,
        probe,
        engine,
        recording,
    };
    // SAFETY: the capture consumes the source synchronously under the
    // row and pitch contract above.
    if let Some(writer) = unsafe { capture.start(px, pitch) } {
        session(|s| s.writer = Some(writer));
    } else {
        session(|s| s.live.start_failed());
        crate::log!("live-report failed id={visit} serial={serial} tick={tick}");
    }
}

// Temporary entry points for the session, input and menu owners.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_report_cancel() {
    cancel()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_report_finish() {
    finish()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_report_visit(id: u32, archive: *const c_char, sha: *const c_char) {
    // SAFETY: the visit supplies two terminated names, copied immediately.
    unsafe { visit(id, CStr::from_ptr(archive), CStr::from_ptr(sha)) }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_report_submit(
    sample: Sample,
    px: *const u8,
    pitch: i32,
    probe: *const c_char,
    engine: *const c_char,
) {
    // Copy the path at submission. Closing a writer after this frame may
    // immediately start a new one with a different output file.
    let path = (sample.tick != 0)
        .then(crate::capture_ffi::active::path)
        .flatten();
    let recording = path
        .as_ref()
        .and_then(|bytes| CStr::from_bytes_until_nul(bytes).ok());
    // SAFETY: the submission hook supplies one valid frame and terminated
    // strings. Null denotes an ordinary launch or a non-recorded visit.
    unsafe {
        submit(
            sample,
            px,
            pitch,
            (!probe.is_null()).then(|| CStr::from_ptr(probe)),
            CStr::from_ptr(engine),
            recording,
        )
    }
}
