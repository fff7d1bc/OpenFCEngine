//! A second recording can extend a retry, a PA rematch, or the airport
//! transfer. Check the current mission before opening a path, and the next
//! header before replacing the current stream. An ordinary menu visit never
//! advances a replay.
use super::continuation::{Decision, Error, Link};
use super::{Dispatch, Reader};
use crate::{
    replay::{Recording, Timeline, cursor::Cursor},
    stdio::{Stream, Text},
};
use core::{
    ffi::{CStr, c_char, c_int, c_void},
    fmt::Write,
    ptr,
};

unsafe extern "C" {
    fn fopen(path: *const c_char, mode: *const c_char) -> *mut c_void;
    fn fclose(stream: *mut c_void) -> c_int;
    fn fgetc(stream: *mut c_void) -> c_int;
    fn feof(stream: *mut c_void) -> c_int;
    fn ferror(stream: *mut c_void) -> c_int;
}

pub(super) fn text(bytes: &[u8]) -> &str {
    CStr::from_bytes_until_nul(bytes)
        .ok()
        .and_then(|s| s.to_str().ok())
        .unwrap_or("")
}

pub enum Ending {
    Retry { mode: u32, phase: u32 },
    Change { success: bool },
}

#[repr(i32)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Advance {
    #[cfg(feature = "module-tests")]
    Invalid = -1,
    Stay,
    Cancel,
    Loaded,
}

fn action(link: Link) -> &'static str {
    match link {
        Link::Campaign => "CW retry",
        Link::Assault => "PA reload",
        Link::Airport => "LAX continuation",
    }
}

impl Reader {
    pub fn empty() -> Self {
        Self {
            file: ptr::null_mut(),
            record: Recording::empty(),
            cursor: Cursor::default(),
            loaded: 0,
            started: 0,
            finished: 0,
            close_posted: 0,
            observed: 0,
            #[cfg(not(feature = "module-tests"))]
            shortcuts: Default::default(),
        }
    }

    pub fn close_file(&mut self) {
        if !self.file.is_null() {
            // SAFETY: this reader owns the stream until the next handover.
            unsafe {
                fclose(core::mem::replace(&mut self.file, ptr::null_mut()));
            }
        }
    }

    pub(super) fn read_path(&mut self, path: &CStr) -> bool {
        // SAFETY: take_stream accepts a null result and takes ownership
        // of any open file even if validation fails.
        unsafe { self.take_stream(fopen(path.as_ptr(), c"rb".as_ptr()), None) }
    }

    /// The caller transfers an open stream or null. No caller may use the
    /// handle again, including after a failed scan.
    pub unsafe fn take_stream(
        &mut self,
        file: *mut c_void,
        timeline: Option<&mut Timeline>,
    ) -> bool {
        let mut next = Self {
            file,
            ..Self::empty()
        };
        #[cfg(not(feature = "module-tests"))]
        let shortcuts = Some(&mut next.shortcuts);
        #[cfg(feature = "module-tests")]
        let shortcuts = None;
        // SAFETY: reading, checking and repositioning the supplied stream are
        // synchronous. No borrowed buffer survives the scan.
        let plan = unsafe {
            Stream::borrow(file, |stream| {
                let plan = crate::replay_ffi::scan(stream, false, None, timeline, shortcuts)?;
                stream.seek(0).then_some(plan)
            })
        }
        .flatten();
        let Some(plan) = plan else {
            next.close_file();
            return false;
        };
        next.record = plan;
        // SAFETY: the scan proved this stream begins with its header. Reading
        // the first row starts the command cursor and applies the camera pair.
        if !matches!(unsafe { next.advance(b'H') }, Some(Dispatch::Ready)) {
            next.close_file();
            return false;
        }
        let record = &next.record;
        crate::console::report(format_args!(
            "replay source={} archive={} samples={}",
            text(&record.exe),
            text(&record.archive),
            record.ticks
        ));
        self.close_file();
        *self = next;
        true
    }

    fn decision(&self, ending: Ending, has_next: bool) -> Result<Decision, Error> {
        if self.file.is_null() || self.finished == 0 {
            return Ok(Decision::Continue);
        }
        let record = &self.record;
        match ending {
            Ending::Retry { mode, phase } => {
                record.restart(mode, phase, self.started != 0, has_next)
            }
            Ending::Change { success } if has_next => record.airport_transfer(success),
            Ending::Change { .. } => Ok(Decision::Continue),
        }
    }

    pub fn follow(&mut self, ending: Ending, path: Option<&CStr>) -> Result<Advance, Error> {
        let link = match self.decision(ending, path.is_some())? {
            Decision::Continue => return Ok(Advance::Stay),
            Decision::Stop(link) => {
                crate::console::report(format_args!("replay ended before {}", action(link)));
                return Ok(Advance::Cancel);
            }
            Decision::Open(link) => link,
        };
        let Some(path) = path else {
            return Err(Error::Destination);
        };
        let mut next = Self::empty();
        if !next.read_path(path) {
            return Err(Error::Destination);
        }
        if let Err(error) = link.accept(&self.record, &next.record) {
            next.close_file();
            return Err(error);
        }
        // visit::load must skip restoring the second save. A linked visit
        // starts with the progress left by the running simulation.
        next.loaded = 1;
        self.close_file();
        *self = next;
        crate::console::report(format_args!(
            "replay following {} archive={}",
            action(link),
            text(&self.record.archive)
        ));
        Ok(Advance::Loaded)
    }

    // Reading the final command can echo notes and invoke an assist.
    // These callbacks must not hold any borrow of the reader.
    pub unsafe fn footer(reader: *mut Self, tick: u32, reason: &CStr, paused: bool) -> bool {
        let Ok(reason) = reason.to_str() else {
            return false;
        };
        let mut row = [0; 96];
        let suffix = if paused { " pause=1" } else { "" };
        if write!(Text(&mut row), "tick={tick} reason={reason}{suffix}").is_err() {
            return false;
        }
        // SAFETY: the reader stays open during the synchronous command. EOF
        // and a read error are distinct even though both return a negative value.
        unsafe {
            if let Err(failure) = super::command(reader, b'Z') {
                failure.report(tick);
                return false;
            }
            let file = (*reader).file;
            let fields = &(*reader).cursor.fields;
            if fields.text() == text(&row)
                && fgetc(file) < 0
                && feof(file) != 0
                && ferror(file) == 0
            {
                return true;
            }
            crate::console::report(format_args!(
                "replay end mismatch at {} expected {} got {fields}",
                (*reader).cursor.rows,
                text(&row)
            ));
        }
        false
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_attach_replay(
    reader: &mut Reader,
    file: *mut c_void,
    timeline: *mut Timeline,
) -> bool {
    // SAFETY: the player passes a fresh stream and an optional independent index.
    unsafe { reader.take_stream(file, timeline.as_mut()) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_check_footer(
    reader: *mut Reader,
    tick: u32,
    reason: *const c_char,
    paused: bool,
) -> bool {
    // SAFETY: the visit owns the reader and terminates the expected reason.
    unsafe { Reader::footer(reader, tick, CStr::from_ptr(reason), paused) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_follow_replay(
    reader: &mut Reader,
    path: *const c_char,
    mode: u32,
    phase: u32,
    change: bool,
    success: bool,
) -> Advance {
    let ending = if change {
        Ending::Change { success }
    } else {
        Ending::Retry { mode, phase }
    };
    // SAFETY: paths originate with the launcher and remain live for this call.
    let path = (!path.is_null()).then(|| unsafe { CStr::from_ptr(path) });
    match reader.follow(ending, path) {
        Ok(step) => step,
        Err(error) => {
            let reason = match error {
                Error::UnexpectedRetry => "invalid CW replay retry",
                Error::RetrySource => "invalid CW replay retry source",
                Error::Transfer => "invalid LAX replay transition",
                Error::Destination | Error::DifferentBuild => {
                    "invalid replay continuation or source build"
                }
            };
            crate::console::report(format_args!("{reason}"));
            Advance::Invalid
        }
    }
}
