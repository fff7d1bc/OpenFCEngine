//! Scans borrow a stream and read from its start. Callers that need to
//! preserve a position must seek back even after a rejected recording.
use crate::{
    replay::{Details, LINE, MAX_FILE, Recording, Timeline, v1},
    stdio::Stream,
};
#[cfg(feature = "module-tests")]
use core::ffi::{c_int, c_void};
pub(crate) mod catalogue;
#[cfg(not(feature = "module-tests"))]
pub(crate) mod library;
#[cfg(not(feature = "module-tests"))]
pub(crate) mod reader;
#[cfg(not(feature = "module-tests"))]
pub(crate) use reader::visit::menu_clock;
mod review;

const _: () = {
    assert!(size_of::<Recording>() == 2348);
    assert!(size_of::<Timeline>() == 16048);
};

pub(crate) fn inspect(
    file: &mut Stream<'_>,
    header_only: bool,
    details: Option<&mut Details>,
    timeline: Option<&mut Timeline>,
) -> Option<Recording> {
    scan(file, header_only, details, timeline, None)
}

/// A header probe identifies a recording for the browser. Playback needs
/// a full scan. Auxiliary outputs can be partially filled on failure.
pub(crate) fn scan(
    file: &mut Stream<'_>,
    header_only: bool,
    details: Option<&mut Details>,
    timeline: Option<&mut Timeline>,
    shortcuts: Option<&mut v1::Shortcuts>,
) -> Option<Recording> {
    let len = usize::try_from(file.length()?).ok()?;
    if len == 0 || len > MAX_FILE || !file.seek(0) {
        return None;
    }
    if let Some(t) = timeline.as_deref() {
        // A tick needs at least one byte and advances by at most 60 units.
        if t.duration > len as u64 * 60
            || t.ticks as usize > len
            || t.next != 0
            || t.last.tick != 0
            || t.last.elapsed != 0
        {
            return None;
        }
    }
    let size = if header_only { len.min(LINE) } else { len };
    let lines = v1::Lines::new(|block| file.read(block), size)?;
    v1::scan(lines, header_only, details, timeline, shortcuts)
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_read_recording(
    file: *mut c_void,
    output: *mut Recording,
    header: c_int,
    details: *mut Details,
    timeline: *mut Timeline,
) -> c_int {
    if output.is_null() {
        return 0;
    }
    // SAFETY: the C owner lends a binary stream and independent initialized
    // outputs for one synchronous scan. No references survive the call.
    let result = unsafe {
        Stream::borrow(file, |file| {
            let at = file.tell();
            if at < 0 {
                return None;
            }
            let result = inspect(file, header != 0, details.as_mut(), timeline.as_mut());
            if file.seek(at) { result } else { None }
        })
    };
    let Some(Some(plan)) = result else { return 0 };
    // SAFETY: only complete plans are published into the caller's slot.
    unsafe { output.write(plan) };
    1
}

/// A legacy map-clock request peeks at the next input or footer.
/// Restore the file position on a failed lookup as well as a match.
pub(crate) fn next_row(
    f: &mut Stream<'_>,
    cursor: &mut crate::replay::cursor::Cursor,
    plan: &mut Recording,
    wanted: u8,
) -> Option<u8> {
    if wanted != b'L' {
        return cursor.advance(plan, wanted, |buf| f.line(buf));
    }
    let pos = f.tell();
    if pos < 0 {
        return None;
    }
    let clock = cursor.lookahead(|buf| f.line(buf));
    if !f.seek(pos) {
        return None;
    }
    cursor.value = clock?;
    Some(b'L')
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_step_replay(
    file: *mut c_void,
    cursor: *mut crate::replay::cursor::Cursor,
    plan: *mut Recording,
    wanted: u8,
) -> c_int {
    // SAFETY: caller probes inspect one unmodified input or output row.
    let (Some(cursor), Some(plan)) = (unsafe { cursor.as_mut() }, unsafe { plan.as_mut() }) else {
        return 0;
    };
    unsafe { Stream::borrow(file, |f| next_row(f, cursor, plan, wanted)) }
        .flatten()
        .map_or(0, c_int::from)
}

#[cfg(feature = "module-tests")]
/// Only Resume can change the camera choices. Validate the entire pair
/// before publishing either half to a running replay.
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_replay_dialog(
    fields: *const core::ffi::c_char,
    tick: u32,
    cameras: *mut [crate::profile::settings::Camera; 2],
) -> c_int {
    if fields.is_null() {
        return 0;
    }
    // SAFETY: fields is the terminated payload of the current replay row.
    let Ok(payload) = unsafe { core::ffi::CStr::from_ptr(fields) }.to_str() else {
        return 0;
    };
    match v1::dialog(payload, tick) {
        None => 0,
        Some(v1::Dialog::Resume(Some(pair))) if !cameras.is_null() => {
            // SAFETY: the C caller provides storage for both players.
            unsafe { cameras.write(pair) };
            1
        }
        Some(_) => 1,
    }
}

#[cfg(feature = "module-tests")]
use crate::replay::endpoint::{Boundary, Finish, Playback, Post};

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_recording_close(boundary: Boundary) -> i32 {
    let end = boundary.recording();
    i32::from(!end.complete) | (i32::from(end.paused) << 1)
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_replay_close(
    source: *const Recording,
    state: Playback,
    in_pause: i32,
) -> i32 {
    const _: () = assert!(size_of::<Playback>() == 32 && size_of::<Boundary>() == 16);
    // SAFETY: the session supplies its validated metadata by shared reference.
    match state.check(unsafe { &*source }, in_pause != 0) {
        Post::Wait => 0,
        Post::Invalid => -1,
        Post::Ready => 1,
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_replay_finish(
    source: *const Recording,
    state: Playback,
    reason: *const core::ffi::c_char,
    paused: i32,
    watching: i32,
    stopping: i32,
) -> i32 {
    // SAFETY: metadata and the terminated visit reason live across this call.
    let (source, reason) = unsafe { (&*source, core::ffi::CStr::from_ptr(reason).to_bytes()) };
    match state.finish(source, reason, paused != 0, watching != 0, stopping != 0) {
        Finish::Stopped => 0,
        Finish::Incomplete => -1,
        Finish::WrongBoundary => -2,
        Finish::ExpectFooter => 1,
        Finish::Posted => 2,
    }
}
