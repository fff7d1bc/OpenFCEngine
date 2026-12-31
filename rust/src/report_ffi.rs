//! An explicit request copies one frame. The main thread records timings
//! without allocating or waiting. Visit changes always join the writer.
mod files;
use crate::{
    exclusive::State,
    profile::settings::user_texture,
    render_ffi::presentation,
    report::{Display, Live, Request, Sample, Visit},
    worker_ffi::Thread,
};
use core::ffi::{CStr, c_char};
use files::{Frame, Job, Target};

unsafe extern "C" {
    fn fc_session_logs() -> *const c_char;
}

struct Writer {
    thread: Thread,
    target: Target,
    visit: u32,
    serial: u32,
    tick: u32,
}

struct Session {
    live: Live,
    writer: Option<Writer>,
}

static SESSION: State<Option<Session>> = State::new(None);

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

fn reap(wait: bool) {
    // SDL publishes completion after the callback has relinquished the frame.
    // Wait outside the session gate, even for an already finished worker.
    let ready = session(|s| {
        s.writer
            .take_if(|writer| wait || writer.thread.is_finished())
    });
    let Some(writer) = ready else { return };
    let saved = writer.thread.join();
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
        let thread = Thread::spawn(c"report", move || job.save().into())?;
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
pub(crate) unsafe fn submit(sample: Sample, px: *const u8, pitch: i32) {
    reap(false);
    let (visit, request) =
        session(|s| (s.live.visit.id, s.live.submit(sample, s.writer.is_some())));
    if request == Request::None {
        return;
    }
    // A new recording can start as soon as the current one closes. Take
    // this frame's path before the bookmark, even if the worker is busy.
    let path = (sample.tick != 0)
        .then(crate::capture_ffi::active::path)
        .flatten();
    let recording = path
        .as_ref()
        .and_then(|bytes| CStr::from_bytes_until_nul(bytes).ok());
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
    let probe = crate::app::probe_directory();
    let identity = crate::app::identity();
    let capture = Capture {
        visit,
        serial,
        tick,
        probe: probe.as_deref(),
        engine: CStr::from_bytes_until_nul(&identity).expect("engine identity"),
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
