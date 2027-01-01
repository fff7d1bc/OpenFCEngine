//! A visit owns one recording and one cursor. Only commands change
//! the simulation. Earlier rows may report drift, echo notes, or grant a
//! recorded assist. Never hold the file or a cursor borrow during delivery.
#[path = "reader/chain.rs"]
pub(crate) mod chain;
#[cfg(not(feature = "module-tests"))]
#[path = "reader/visit.rs"]
pub(crate) mod visit;
#[cfg(not(feature = "module-tests"))]
use crate::replay::continuation;
#[cfg(feature = "module-tests")]
#[path = "../replay/continuation.rs"]
mod continuation;
use crate::{
    capture_ffi,
    replay::{Recording, cursor::Cursor},
    stdio::Stream,
};
use core::ffi::{c_int, c_void};

#[repr(C)]
pub struct Reader {
    pub file: *mut c_void,
    pub record: Recording,
    pub cursor: Cursor,
    pub loaded: c_int,
    pub started: c_int,
    pub finished: c_int,
    pub close_posted: c_int,
    pub observed: u32,
    // The C caller fixtures step commands explicitly. Only a running
    // visit needs to schedule them at the correct listener.
    #[cfg(not(feature = "module-tests"))]
    shortcuts: crate::replay::v1::Shortcuts,
}

const _: () = {
    assert!(size_of::<Cursor>() == 1428);
    #[cfg(feature = "module-tests")]
    {
        // The C fixture reads the six Input words as fields of its cursor.
        use core::mem::offset_of;
        assert!(size_of::<Input>() == 24 && offset_of!(Cursor, sample) == 4);
        assert!(offset_of!(Cursor, value) == 28 && offset_of!(Cursor, fields) == 32);
        assert!(size_of::<Reader>() == 3808 && offset_of!(Reader, cursor) == 2356);
        assert!(offset_of!(Reader, loaded) == 3784 && offset_of!(Reader, observed) == 3800);
    }
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_watch_drift(tick: u32);
    #[cfg(feature = "module-tests")]
    fn fc_assist_command(id: u32) -> i32;
}

enum Dispatch {
    Ready,
    Drift(u32),
    Assist(u32),
}

impl Reader {
    /// The incoming file is open on the engine thread and exclusively
    /// available until this read returns. Echoing a note only signals the
    /// output worker, whose stream is always a different handle.
    unsafe fn advance(&mut self, wanted: u8) -> Option<Dispatch> {
        // Seed the modal row with any Remember Last change since the
        // previous row. An explicit camera extension replaces both slots.
        #[cfg(not(feature = "module-tests"))]
        if wanted == b'D' {
            self.record.cameras = crate::camera_ffi::preferences(|p| p.pair());
        }
        // SAFETY: the owner lends its file to a sequence of reads. No
        // engine callback can occur while this temporary stream is live.
        unsafe {
            Stream::borrow(self.file, |stream| {
                loop {
                    let kind = crate::replay_ffi::next_row(
                        stream,
                        &mut self.cursor,
                        &mut self.record,
                        wanted,
                    )?;
                    let tick = self.cursor.sample.tick;
                    if kind == wanted {
                        #[cfg(not(feature = "module-tests"))]
                        if matches!(kind, b'H' | b'D') {
                            crate::camera_ffi::preferences(|p| p.watch(self.record.cameras));
                        }
                        return Some(Dispatch::Ready);
                    }
                    match kind {
                        b'M' => capture_ffi::push(b'E', format_args!("tick={tick} kind=mark")),
                        b'E' => capture_ffi::push(b'E', format_args!("{}", self.cursor.fields)),
                        b'P' => return Some(Dispatch::Drift(tick)),
                        b'A' => return Some(Dispatch::Assist(self.cursor.value)),
                        _ => return None,
                    }
                }
            })
        }?
    }
}

/// Read through observations to the requested command. The caller reports
/// errors only after returning, including in the fixture that catches them.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
unsafe extern "C" fn fc_play_command(reader: *mut Reader, wanted: u8) -> c_int {
    loop {
        // SAFETY: the caller holds this visit and its file open. Dispatch
        // contains only values, so no reference crosses a viewer or aid hook.
        match unsafe { (*reader).advance(wanted) } {
            Some(Dispatch::Ready) => return 1,
            Some(Dispatch::Drift(tick)) => {
                #[cfg(not(feature = "module-tests"))]
                crate::viewer::drift(tick);
                #[cfg(feature = "module-tests")]
                unsafe {
                    fc_watch_drift(tick)
                };
            }
            Some(Dispatch::Assist(id)) => {
                #[cfg(feature = "module-tests")]
                let accepted = unsafe { fc_assist_command(id) != 0 };
                #[cfg(not(feature = "module-tests"))]
                let accepted = crate::lifecycle::assist(id);
                if !accepted {
                    return -1;
                }
            }
            None => return 0,
        }
    }
}

#[cfg(not(feature = "module-tests"))]
use crate::replay::inputs;
#[cfg(feature = "module-tests")]
#[path = "../replay/inputs.rs"]
mod inputs;
use crate::replay::v1::Input;
use inputs::{Inputs, SampleError, Seed};
const _: () = assert!(size_of::<Inputs>() == 52);

#[cfg(not(feature = "module-tests"))]
use crate::{observation_ffi::events, stream_ffi::loading};

#[cfg(feature = "module-tests")]
#[repr(C)]
struct Counts {
    delivered: u32,
    deferred: u32,
}

// Standalone desktop recording tests supply only the load and event probes.
#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_end_recorded_load() -> Counts;
    fn fc_record_events(tick: u32, writing: i32, pads: i32);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_open_inputs(inputs: &mut Inputs, begin: bool) {
    if begin {
        inputs.begin();
        return;
    }
    // The opening header already includes the current preferences.
    #[cfg(not(feature = "module-tests"))]
    crate::camera_ffi::preferences(|p| p.take_edits());
    for value in inputs.open() {
        capture_ffi::push(b'S', format_args!("seed={value}"));
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_choose_seed(
    inputs: &mut Inputs,
    live: u32,
    cursor: &Cursor,
    replaying: bool,
    writing: bool,
) -> u32 {
    let choice = inputs.seed(live, replaying.then_some(cursor.value), writing);
    if let Seed::Echo(value) = choice {
        capture_ffi::push(b'S', format_args!("seed={value}"));
    }
    choice.value()
}

impl Reader {
    fn playing(&self) -> bool {
        !self.file.is_null() && self.started != 0 && self.finished == 0
    }
    fn running(&self, writing: bool) -> bool {
        writing || self.playing()
    }
}

#[derive(Debug)]
enum Failure {
    Sample(SampleError),
    Command { row: u32, wanted: u8 },
    Assist(u32),
}

impl From<SampleError> for Failure {
    fn from(value: SampleError) -> Self {
        Self::Sample(value)
    }
}

/// No mutable reference to the reader survives dispatch. An assist can
/// itself produce journal events and read the active tick.
unsafe fn command(reader: *mut Reader, wanted: u8) -> Result<(), Failure> {
    // SAFETY: this reader lives until the end of the visit.
    unsafe {
        match fc_play_command(reader, wanted) {
            1 => Ok(()),
            0 => Err(Failure::Command {
                row: (*reader).cursor.rows,
                wanted,
            }),
            _ => Err(Failure::Assist((*reader).cursor.sample.tick)),
        }
    }
}

impl Failure {
    fn report(self, tick: u32) {
        use crate::console::report;
        match self {
            Self::Sample(reason) => report(format_args!(
                "replay sample rejected at tick={tick} reason={reason:?}"
            )),
            Self::Command { row, wanted } => report(format_args!(
                "replay order mismatch row={row} expected {}",
                char::from(wanted)
            )),
            Self::Assist(at) => report(format_args!("replay assist failed at tick={at}")),
        }
    }
}

unsafe fn sample(
    reader: *mut Reader,
    inputs: *mut Inputs,
    writing: bool,
    pads: bool,
) -> Result<bool, Failure> {
    // SAFETY: the desktop owns both slots on the session thread. Copy
    // values across all callback boundaries. No game state is loaned out.
    let (active, replaying, close, batches, first) = unsafe {
        let r = &*reader;
        (
            r.running(writing),
            !r.file.is_null(),
            r.record.close_tick,
            r.record.batch_count,
            (*inputs).tick == 0,
        )
    };
    if !active {
        return Ok(false);
    }
    let delivered = if first {
        // SAFETY: the load phase has ended, including in the standalone
        // fixture where an inert C probe takes the place of the real loader.
        #[cfg(feature = "module-tests")]
        let Counts {
            delivered,
            deferred,
        } = unsafe { fc_end_recorded_load() };
        #[cfg(not(feature = "module-tests"))]
        let (delivered, deferred) = loading::finish();
        if replaying {
            crate::console::report(format_args!(
                "replay load batches={delivered}/{batches} deferred={deferred}"
            ));
        }
        delivered
    } else {
        0
    };
    // SAFETY: the slot belongs to this visit. A command may observe
    // this tick once the short mutable access ends.
    let tick = unsafe {
        (*inputs).advance(
            close,
            delivered,
            if replaying { batches } else { delivered },
        )?
    };
    #[cfg(feature = "module-tests")]
    unsafe {
        fc_record_events(tick, writing as i32, pads as i32);
    }
    #[cfg(not(feature = "module-tests"))]
    events::record(tick, writing, pads);
    if !replaying {
        return Ok(false);
    }
    // SAFETY: the reader remains open from visit start through the footer.
    unsafe {
        command(reader, b'T')?;
        if (*reader).cursor.sample.tick != tick {
            return Err(SampleError::WrongTick.into());
        }
    }
    Ok(true)
}

/// Return the distinction between ordinary live input and a recorded
/// clock. Keep error reporting outside Rust in callers with recovery hooks.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_sample_commands(
    reader: *mut Reader,
    inputs: *mut Inputs,
    writing: bool,
    pads: bool,
) -> i32 {
    // SAFETY: pointers designate disjoint, initialized session slots.
    match unsafe { sample(reader, inputs, writing, pads) } {
        Ok(has_clock) => i32::from(has_clock),
        Err(fault) => {
            fault.report(unsafe { (*inputs).tick });
            -1
        }
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_publish_commands(r: &Reader, inputs: &mut Inputs, live: &mut Input) -> bool {
    let recorded = (!r.file.is_null()).then_some(r.cursor.sample);
    if let Some(input) = inputs.publish(*live, recorded) {
        *live = input;
        let Input {
            tick,
            clock,
            delta,
            actions: [a, b],
            other,
        } = input;
        capture_ffi::push(
            b'T',
            format_args!("tick={tick} clock={clock} delta={delta} a={a} b={b} other={other}"),
        );
        return recorded.is_some();
    }
    false
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_map_time(reader: &Reader, inputs: &Inputs, live: u32) -> u32 {
    let tick = inputs.tick;
    let (clock, emit_clock) = if reader.file.is_null() {
        (live, true)
    } else {
        let recorded = reader.record.map_clocks != 0;
        let source = if recorded { "recorded" } else { "legacy" };
        let clock = reader.cursor.value;
        crate::console::report(format_args!(
            "replay map-clock tick={tick} source={source} clock={clock} live={live}"
        ));
        (clock, recorded)
    };
    // Legacy lookahead estimates the clock. Echoing the estimate would
    // insert an extra command into the comparison recording.
    if emit_clock {
        capture_ffi::push(
            b'E',
            format_args!("tick={tick} kind=map-clock clock={clock}"),
        );
    }
    clock
}
