//! The viewer owns its time index and display history. The returned
//! note borrows the caller's details until its next edit.
#[cfg(feature = "module-tests")]
use crate::replay::{
    Details, MARKS, Mark, Point,
    review::{History, picture_due},
};
#[cfg(feature = "module-tests")]
use core::ffi::c_char;
#[cfg(feature = "module-tests")]
use core::ffi::c_int;

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_watch_index_tick(t: *mut super::Timeline, tick: u32, delta: u32) {
    // SAFETY: the isolated viewer owns a writable, initialized index.
    unsafe { (*t).advance(tick, delta) };
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_watch_index_end(t: *mut super::Timeline) -> c_int {
    // SAFETY: as for fc_watch_index_tick.
    unsafe { (*t).finish().is_some() }.into()
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_watch_remember(h: *mut History, tick: u32, elapsed: u64) {
    // SAFETY: only the viewer records a picture in the zero-initialized history.
    unsafe { (*h).remember(Point { tick, elapsed }) };
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_watch_back(h: *const History, tick: u32, elapsed: u64) -> Point {
    // SAFETY: the caller holds the history for this synchronous lookup.
    unsafe { (*h).back(Point { tick, elapsed }) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_watch_picture_due(tick: u32, target: u32, exact: u32) -> c_int {
    picture_due(tick, target, exact != 0).into()
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_watch_pending(d: *mut Details, marks: *const Mark, count: u32) -> c_int {
    if count == 0 {
        return 1;
    }
    if count as usize > MARKS || marks.is_null() || d.is_null() {
        return 0;
    }
    // SAFETY: details and edits are separate, initialized fields in the
    // session. The caller has stopped writing the pending rows.
    unsafe { (*d).merge(core::slice::from_raw_parts(marks, count as usize)) }.into()
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_watch_mark_tick(d: *const Details, row: u32) -> u32 {
    if row == 0 {
        return 0;
    }
    // SAFETY: the viewer has validated its details before selecting a row.
    unsafe { (*d).mark_tick(row) }
}

#[cfg(feature = "module-tests")]
#[repr(C)]
struct Selection {
    note: *const c_char,
    next_row: u32,
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_watch_bookmarks_at(
    d: *const Details,
    tick: u32,
    selected: u32,
) -> Selection {
    // SAFETY: the pause panel borrows the details until the menu closes.
    // The returned C string points into the same allocation.
    let marks = unsafe { (*d).bookmarks(tick, selected) };
    Selection {
        note: marks.note.map_or(core::ptr::null(), |n| n.as_ptr().cast()),
        next_row: marks.next_row,
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_replay_decode_bookmark(
    fields: *const c_char,
    tick: u32,
    text: *mut u8,
) -> c_int {
    // SAFETY: the isolated content fixture supplies a terminated row.
    let Ok(fields) = unsafe { core::ffi::CStr::from_ptr(fields) }.to_str() else {
        return -1;
    };
    if !fields.contains(" kind=bookmark") {
        return 0;
    }
    let Some(note) = crate::replay::v1::note(fields, tick) else {
        return -1;
    };
    if !text.is_null() {
        // SAFETY: optional independent output has room for a full note.
        unsafe { core::ptr::copy_nonoverlapping(note.as_ptr(), text, note.len()) };
    }
    1
}
