//! One recording covers a single mission visit. The next visit can reuse the
//! running world only after a validated retry or the LAX archive change.
//! Desktop controls and the automatic comparison runner use the same cursor.
use super::{
    Reader,
    chain::{Advance, Ending, text},
    fc_open_inputs,
    inputs::Inputs,
};
use crate::{
    camera_ffi,
    capture_ffi::{active as capture, push},
    exclusive::State,
    lifecycle::world,
    maps_ffi::chooser,
    observation::start::{self, Error, Header, Start},
    observation_ffi::events,
    profile::progress::{self, Progress},
    replay::endpoint::{Boundary, Finish, Playback, Post},
    sdl_ffi,
    stream_ffi::loading,
    viewer::session as viewer,
};
use alloc::ffi::CString;
use core::{
    ffi::{CStr, c_char},
    ptr,
};

#[path = "visit/control.rs"]
mod control;
#[path = "visit/samples.rs"]
mod samples;
pub(crate) use control::{
    Source, attach, drive, menu_clock, pause_choice, pause_record, post_close, shutdown,
    window_exit,
};
pub(crate) use samples::{
    command_input, map_clock, observe, picture, publish, seed, shortcut, timed, timed_replay,
};

#[derive(Default)]
struct Evidence {
    pads: bool,
    spawns: bool,
    debris: bool,
    last_id: u32,
    visual: u32,
}

struct Opening {
    id: u32,
    retain: bool,
    archive: &'static str,
    digest: [u8; 65],
    engine: [u8; 65],
    header: Header,
}

struct Tape {
    reader: Reader,
    inputs: Inputs,
    initial: Progress,
    opening: Option<Opening>,
    evidence: Evidence,
    next: Option<CString>,
    linked: bool,
    returned: u32,
    dialog: u32,
    closed_paused: bool,
}

// SAFETY: the only pointer is a uniquely owned FILE. The game thread opens,
// advances and closes it. Neither the output worker nor the viewer process
// receives this pointer.
unsafe impl Send for Tape {}

impl Tape {
    fn new() -> Self {
        Self {
            reader: Reader::empty(),
            inputs: Inputs::default(),
            initial: [0; progress::BYTES],
            opening: None,
            evidence: Evidence::default(),
            next: None,
            linked: false,
            returned: 0,
            dialog: 0,
            closed_paused: false,
        }
    }

    fn replay(&self) -> bool {
        !self.reader.file.is_null()
    }

    fn running(&self) -> bool {
        self.reader.running(capture::fc_capture_active())
    }

    fn begin(&mut self) {
        self.inputs.begin();
        self.initial = world(|r| start::snapshot(r, self.replay()));
    }

    fn discard_pending(&mut self) {
        self.opening = None;
        self.inputs.discard_pending();
    }

    fn playback(&self, boundary: Boundary) -> Playback {
        let r = &self.reader;
        Playback {
            boundary,
            consumed: r.cursor.sample.tick,
            observed: r.observed,
            started: (r.started != 0).into(),
            running: self.running().into(),
            finished: (r.finished != 0).into(),
            following: self.next.is_some().into(),
            posted: (r.close_posted != 0).into(),
        }
    }

    fn advance(&mut self, ending: Ending) -> bool {
        match self.reader.follow(ending, self.next.as_deref()) {
            Ok(Advance::Cancel) => false,
            Ok(Advance::Stay) => true,
            Ok(Advance::Loaded) => {
                self.next = None;
                self.linked = true;
                true
            }
            Err(_) => fatal(c"invalid replay transition"),
        }
    }

    fn expect(&mut self, reason: &CStr, paused: bool) {
        // SAFETY: the game loop owns this stream. Assists dispatch against
        // the world's event journal, independently of the replay cursor.
        if !unsafe { Reader::footer(&mut self.reader, self.inputs.tick, reason, paused) } {
            fatal(c"invalid replay footer");
        }
    }
}

static VISIT: State<Option<Tape>> = State::new(None);
fn with<T>(f: impl FnOnce(&mut Tape) -> T) -> T {
    VISIT
        .try_with(|t| f(t.get_or_insert_with(Tape::new)))
        .expect("nested recording visit")
}

fn fatal(reason: &'static CStr) -> ! {
    unsafe extern "C" {
        fn fc_player_fatal(format: *const c_char, ...) -> !;
    }
    // SAFETY: both strings are terminated static literals.
    unsafe { fc_player_fatal(c"%s".as_ptr(), reason.as_ptr()) }
}

pub(crate) fn load() -> i32 {
    with(|v| {
        if !v.replay() || v.reader.loaded != 0 {
            return 0;
        }
        world(|r| start::restore(r, &v.reader.record));
        v.reader.loaded = 1;
        1
    })
}

pub(crate) fn tick() -> u32 {
    with(|v| v.inputs.tick)
}
pub(crate) fn replaying() -> bool {
    with(|v| v.replay())
}
pub(crate) fn recorded_ballot() -> bool {
    with(|v| v.reader.playing() && v.reader.record.ballot != 0)
}
pub(crate) fn running() -> bool {
    with(|v| v.running())
}
pub(crate) fn finished() -> bool {
    with(|v| v.reader.finished != 0)
}
pub(crate) fn posted() -> bool {
    with(|v| v.reader.close_posted != 0)
}

fn players() -> u8 {
    world(|r| r.u8(start::PROGRESS + progress::PLAYERS as u32))
}

pub(crate) fn begin() {
    with(|v| {
        if v.opening.is_none()
            && !v.running()
            && v.reader.finished == 0
            && (v.replay() || capture::fc_record_enabled())
            && (chooser::fc_custom_active() == 0 || players() == 1)
        {
            v.begin();
        }
    });
}

pub(crate) fn discard_pending() {
    with(Tape::discard_pending);
}

pub(crate) fn open(
    archive: &'static str,
    digest: [u8; 65],
    id: u32,
    engine: [u8; 65],
    probe: bool,
    assisted: bool,
) {
    with(|v| {
        let replay = v.replay();
        let custom = chooser::fc_custom_active() != 0;
        if !replay {
            // Preserve a disk failure for the rest of the affected visit.
            capture::fc_clear_record_error();
            if !capture::fc_record_enabled() {
                return;
            }
            if custom && players() != 1 {
                crate::log!("custom recording skipped players={}", players());
                v.discard_pending();
                return;
            }
        } else if v.reader.started != 0
            || archive != text(&v.reader.record.archive)
            || text(&digest) != text(&v.reader.record.sha)
        {
            crate::log!("replay archive mismatch {archive}");
            fatal(c"replay archive mismatch");
        }
        if v.inputs.pending == 0 {
            v.begin();
        }
        let start = Start {
            progress: v.initial,
            cameras: camera_ffi::preferences(|p| p.pair()),
            custom: custom.into(),
            assisted: (!replay && assisted).into(),
            linked: v.linked.into(),
        };
        let source = replay.then_some(&v.reader.record);
        let header = match world(|r| start.header(r, source)) {
            Ok(h) => h,
            Err(Error::ChangedProgress) => fatal(c"replay reload progress mismatch"),
            Err(Error::MissingSession) => fatal(c"missing replay initialization boundary"),
            Err(Error::ChangedWord(i)) => {
                crate::log!("replay reload state mismatch at word {i}");
                fatal(c"replay reload state mismatch");
            }
        };
        let opening = Opening {
            id,
            retain: !probe && !replay,
            archive,
            digest,
            engine,
            header,
        };
        if replay {
            // The reader must apply carry and start before the next menu action.
            v.start_recording(opening);
        } else {
            // A successful setup lookup alone cannot produce a playable file.
            v.opening = Some(opening);
        }
    });
}

/// Both the archive and any LAN agreement are now confirmed. Arm capture
/// before the first seed, load batch or event, including on a direct retry.
pub(crate) fn confirm_launch() {
    with(|v| {
        if let Some(opening) = v.opening.take() {
            v.start_recording(opening);
        }
    });
}

impl Tape {
    fn start_recording(&mut self, opening: Opening) {
        let replay = self.replay();
        if !viewer::watching() && !capture::fc_start_recording(opening.id, opening.retain) {
            self.inputs = Inputs::default();
            crate::log!("recording failed to open");
            if replay {
                fatal(c"replay comparison log unavailable");
            }
            return;
        }
        let mut header = opening.header;
        if !replay {
            header.ballot = crate::lan_ffi::reserved();
        }
        self.evidence = Evidence {
            pads: header.pads,
            spawns: header.spawns,
            debris: header.debris,
            ..Evidence::default()
        };
        self.dialog = 0;
        self.closed_paused = false;
        let exe = CStr::from_bytes_until_nul(&opening.engine)
            .expect("engine identity")
            .to_str()
            .expect("hexadecimal engine identity");
        let archive = opening.archive;
        let digest = text(&opening.digest);
        push(
            b'H',
            format_args!("version=1 exe={exe} archive={archive} sha={digest} {header}"),
        );
        fc_open_inputs(&mut self.inputs, false);
        if replay {
            self.reader.started = 1;
        }
        let source = replay.then_some(&self.reader.record);
        // SAFETY: the validated header is immutable during batch setup.
        unsafe { loading::fc_start_recorded_load(source.map_or(ptr::null(), ptr::from_ref)) };
        events::fc_record_events(0, capture::fc_capture_active().into(), header.pads.into());
    }
}

pub(crate) fn retry(mode: u32, phase: u32) -> bool {
    with(|v| !v.replay() || v.advance(Ending::Retry { mode, phase }))
}

pub(crate) fn close(reason: &CStr, success: bool) {
    let watching = viewer::watching();
    let stopping = watching && viewer::fc_watch_stopping() != 0;
    let complete = with(|v| {
        if !v.running() {
            v.discard_pending();
            return false;
        }
        let replay = v.replay();
        let tick = v.inputs.tick;
        if replay {
            let at = v.playback(Boundary {
                tick,
                ..Boundary::default()
            });
            match at.finish(
                &v.reader.record,
                reason.to_bytes(),
                v.closed_paused,
                watching,
                stopping,
            ) {
                Finish::Stopped => return false,
                Finish::Incomplete => {
                    crate::log!(
                        "incomplete replay at {} of {}",
                        at.consumed,
                        v.reader.record.ticks
                    );
                    fatal(c"incomplete replay");
                }
                Finish::WrongBoundary => fatal(c"replay did not reach its close boundary"),
                Finish::ExpectFooter => v.expect(reason, false),
                Finish::Posted => (),
            }
        }
        if tick == 0 {
            loading::fc_end_recorded_load();
        }
        let action = reason.to_str().expect("ASCII visit outcome");
        let pause = if v.closed_paused { " pause=1" } else { "" };
        push(b'Z', format_args!("tick={tick} reason={action}{pause}"));
        capture::fc_end_recording();
        events::fc_record_events(0, 0, 0);
        v.discard_pending();
        v.inputs.timed = 0;
        v.inputs.publishing = 0;
        if replay {
            if capture::fc_record_status() < 0 {
                fatal(c"replay comparison log failed");
            }
            if v.reader.close_posted != 0 {
                crate::log!("replay endpoint tick={tick} reason={action}");
            }
            crate::log!(
                "replay ended tick={tick} reason={action} expected={}",
                v.reader.cursor.fields
            );
            v.reader.finished = 1;
            v.returned = sdl_ffi::ticks() as u32;
            // Opening Lax2 closes Lax1 in place, without a second menu load.
            if v.next.is_some() && action == "change" {
                v.advance(Ending::Change { success });
            }
        }
        replay
    });
    if complete && watching {
        viewer::fc_watch_finish(1);
    }
}
