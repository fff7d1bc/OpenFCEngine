//! The desktop owns names, file identities and publication handles.
//! Sorting, descriptions and annotations depend only on the recording.
use super::{Stream, inspect};
use crate::replay::{
    Details, LINE, MAX_FILE, Mark,
    catalogue::{DAMAGED, Entry, MAX_ENTRIES, READY, insert, tail},
    output, v1,
};
use core::{
    ffi::{c_int, c_void},
    mem::MaybeUninit,
    ptr, slice,
};

// Cross-language arrays must agree about both field strides and alignment.
const _: () = {
    assert!(size_of::<Entry>() == if cfg!(windows) { 760 } else { 1272 });
    assert!(size_of::<Mark>() == 280);
    assert!(size_of::<Details>() == 35864);
};

#[repr(C)]
pub(crate) struct Catalog {
    pub(crate) count: u32,
    pub(crate) omitted: u32,
    pub(crate) errors: u32,
    pub(crate) entries: [MaybeUninit<Entry>; MAX_ENTRIES],
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_index_replay(catalog: *mut Catalog, candidate: *const Entry) {
    // SAFETY: the OS enumerator passes a separate initialized candidate and a
    // table with count initialized entries. The rest of the table is spare.
    let (catalog, entry) = unsafe { (&mut *catalog, *candidate) };
    let used = catalog.count as usize;
    if used > MAX_ENTRIES || entry.folder().is_none() {
        return;
    }
    if used < MAX_ENTRIES {
        catalog.entries[used].write(entry);
        catalog.count += 1;
    } else {
        catalog.omitted = catalog.omitted.saturating_add(1);
    }
    // SAFETY: only the initialized prefix (including the new slot) is visible.
    let slots = unsafe {
        slice::from_raw_parts_mut(catalog.entries.as_mut_ptr().cast(), catalog.count as usize)
    };
    insert(slots, used, entry);
}

pub(crate) fn describe(file: &mut Stream<'_>, entry: &mut Entry, header: bool) -> Option<()> {
    if !header {
        entry.status = DAMAGED;
        entry.ticks = 0;
        if entry.size > MAX_FILE as u64 {
            return None;
        }
    }
    let at = file.tell();
    if at < 0 {
        return None;
    }
    let result = inspect(file, true, None, None);
    if !file.seek(at) {
        return None;
    }
    entry.identify(&result?);
    if header {
        return Some(());
    }
    let n = usize::try_from(entry.size).ok()?.min(LINE);
    let mut buffer = [0; LINE];
    let row = &mut buffer[..n];
    // Match the physical end even if the cached size was stale.
    let size = file.length()?;
    if size < n as i64 || !file.seek(size - n as i64) || !file.read(row) {
        return None;
    }
    match tail(row, entry.size) {
        Err(status) => entry.status = status,
        Ok(ticks) => {
            entry.status = READY;
            entry.ticks = ticks;
        }
    }
    Some(())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_describe_replay(
    file: *mut c_void,
    entry: *mut Entry,
    header_only: c_int,
) -> c_int {
    // SAFETY: the caller holds the entire entry and its pinned binary stream.
    let Some(entry) = (unsafe { entry.as_mut() }) else {
        return 0;
    };
    unsafe { Stream::borrow(file, |file| describe(file, entry, header_only != 0)) }
        .flatten()
        .is_some()
        .into()
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_replay_inspect(
    file: *mut c_void,
    entry: *const Entry,
    details: *mut Details,
) -> c_int {
    if details.is_null() {
        return 0;
    }
    // SAFETY: C owns a full writable details object disjoint from the entry.
    // Zeroing the integer-only record also clears all unused notes.
    unsafe { ptr::write_bytes(details, 0, 1) };
    let Some(entry) = (unsafe { entry.as_ref() }) else {
        return 0;
    };
    if entry.status != READY || entry.size == 0 {
        return 0;
    }
    // SAFETY: borrowed only for this scan. Restore the position on error too.
    let valid = unsafe {
        Stream::borrow(file, |file| {
            let at = file.tell();
            if at < 0 {
                return false;
            }
            let result = inspect(file, false, details.as_mut(), None);
            file.seek(at) && result.is_some_and(|r| r.ticks == entry.ticks)
        })
    };
    if valid == Some(true) {
        return 1;
    }
    // A bad footer must not leave the caller with usable partial results.
    unsafe { ptr::write_bytes(details, 0, 1) };
    0
}

pub(crate) fn annotate(
    source: &mut Stream<'_>,
    dest: &mut Stream<'_>,
    marks: &[Mark],
) -> Option<()> {
    inspect(source, false, None, None)?;
    let len = usize::try_from(source.length()?).ok()?;
    if !source.seek(0) || dest.length()? != 0 || !dest.seek(0) {
        return None;
    }
    let lines = v1::Lines::new(|buf| source.read(buf), len)?;
    let out = output::annotate(lines, marks, |b| dest.write(b))?;
    if !dest.flush() || dest.tell() != out.bytes as i64 {
        return None;
    }
    inspect(dest, false, None, None)?;
    Some(())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_copy_replay_notes(
    source: *mut c_void,
    dest: *mut c_void,
    marks: *const Mark,
    count: u32,
) -> c_int {
    if marks.is_null() || !(1..=crate::replay::MARKS).contains(&(count as usize)) || source == dest
    {
        return 0;
    }
    // SAFETY: source stays pinned. The destination is a private temporary
    // file. Notes are borrowed for this call and never reordered in place.
    unsafe {
        let marks = slice::from_raw_parts(marks, count as usize);
        Stream::borrow(source, |src| {
            Stream::borrow(dest, |dst| annotate(src, dst, marks))
        })
    }
    .flatten()
    .flatten()
    .is_some()
    .into()
}
