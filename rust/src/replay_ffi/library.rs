//! The browser keeps an ordered snapshot, never a borrowed directory or
//! stream. The native adapter owns each temporary file through publication
//! and checks the exact file identity each time a snapshot is reopened.
use crate::{
    replay::{
        MARKS, Mark,
        catalogue::{CURRENT, Catalog, Entry, FOLDERS, READY, ReplayFile},
    },
    replay_ffi::catalogue,
    replay_names,
    stdio::{Stream, Text},
};
use core::{
    ffi::{c_char, c_void},
    ptr::{self, NonNull},
};

type Handle = *mut c_void;
unsafe extern "C" {
    fn fc_enumerate_replays(
        context: Handle,
        folders: *const *const c_char,
        index: unsafe extern "C" fn(Handle, *const ReplayFile),
        read: unsafe extern "C" fn(Handle, Handle),
    ) -> u32;
    #[cfg(windows)]
    fn fc_probe_recording(roots: Handle, file: *mut ReplayFile) -> Handle;
    fn fc_pin_recording(folder: *const c_char, file: *const ReplayFile) -> Handle;
    #[cfg(not(windows))]
    fn fc_unlink_recording(folder: *const c_char, file: *const ReplayFile, pin: Handle) -> i32;
    #[cfg(windows)]
    fn fc_capture_clock(out: *mut replay_names::Stamp) -> i32;
    fn fc_prepare_replay_copy(folder: *const c_char, id: *mut u64) -> Handle;
    fn fc_reserve_replay_copy(
        token: Handle,
        final_name: *const c_char,
        temp: *const c_char,
        dest: *mut Handle,
    ) -> i32;
    fn fc_finish_replay_copy(
        token: Handle,
        valid: i32,
        saved: *mut ReplayFile,
        verify: *mut Handle,
    ) -> i32;
    fn fclose(file: Handle) -> i32;
}

/// Incomplete and damaged entries can be selected for manual removal.
pub(crate) fn pin(source: &ReplayFile) -> Option<NonNull<c_void>> {
    let folder = source.folder()?;
    // SAFETY: reopen checks the immutable snapshot against this folder.
    NonNull::new(unsafe { fc_pin_recording(folder.as_ptr(), source) })
}
pub(crate) fn playable(entry: &Entry) -> Option<NonNull<c_void>> {
    if entry.status != READY || entry.source.size == 0 {
        return None;
    }
    pin(&entry.source)
}

#[cfg(not(windows))]
pub(crate) unsafe fn delete(source: &ReplayFile, pin: Handle) -> i32 {
    // SAFETY: the native operation always consumes this read pin, even
    // when an unknown directory index prevents a reopen.
    let folder = source.folder().map_or(ptr::null(), |name| name.as_ptr());
    unsafe { fc_unlink_recording(folder, source, pin) }
}

fn describe_and_close(file: NonNull<c_void>, entry: &mut Entry) -> bool {
    // SAFETY: the adapter transferred one read stream with a known size.
    // The borrow ends before close. Even a damaged header keeps this row.
    unsafe {
        Stream::borrow(file.as_ptr(), |f| catalogue::describe(f, entry, false));
        fclose(file.as_ptr()) == 0
    }
}

unsafe extern "C" fn index(context: Handle, candidate: *const ReplayFile) {
    // SAFETY: the enumerator lends one initialized snapshot. The context
    // is the exclusive catalog borrow passed to this synchronous scan.
    let catalog = unsafe { &mut *context.cast::<Catalog>() };
    catalog.insert(Entry::from(unsafe { *candidate }));
}

unsafe extern "C" fn inspect_entries(context: Handle, _roots: Handle) {
    // SAFETY: called once after enumeration, with all index calls complete.
    let catalog = unsafe { &mut *context.cast::<Catalog>() };
    catalog.inspect(|entry| {
        #[cfg(windows)]
        // SAFETY: the scan holds both directory handles across this callback.
        // Discover the file ID and date only for the newest candidates.
        let file = NonNull::new(unsafe { fc_probe_recording(_roots, &mut entry.source) });
        #[cfg(not(windows))]
        let file = pin(&entry.source);
        let Some(file) = file else { return false };
        describe_and_close(file, entry);
        true
    });
}

pub(crate) fn scan(catalog: &mut Catalog) {
    catalog.clear();
    let folders = FOLDERS.map(|name| name.as_ptr());
    // SAFETY: callbacks use this opaque borrow synchronously. The adapter
    // releases the directory handles before returning its own error count.
    let errors = unsafe {
        fc_enumerate_replays(
            ptr::from_mut(catalog).cast(),
            folders.as_ptr(),
            index,
            inspect_entries,
        )
    };
    catalog.errors += errors;
}

const FAILED: i32 = 0;
const REFRESH: i32 = 2;

/// Before publication a failed write may be retried. Once the copy has a
/// final name, any error only requests a refresh of the existing result.
pub(crate) fn save(entry: &Entry, marks: &[Mark], saved: Option<&mut Entry>) -> i32 {
    if !(1..=MARKS).contains(&marks.len()) {
        return FAILED;
    }
    let Some(source) = playable(entry) else {
        return FAILED;
    };
    let result = publish(source, marks, saved);
    // SAFETY: no borrowed source survives annotation or publication.
    unsafe { fclose(source.as_ptr()) };
    result
}

/// Use one time and pinned directory for all Windows attempts. A POSIX
/// copy has one random name and must not retry a collision.
fn reserve(token: Handle, _id: u64) -> Option<NonNull<c_void>> {
    #[cfg(windows)]
    let stamp = {
        let mut stamp = replay_names::Stamp::default();
        // SAFETY: the host fills a local timestamp.
        if unsafe { fc_capture_clock(&mut stamp) } == 0 {
            return None;
        }
        stamp
    };
    let attempts = if cfg!(windows) { 64 } else { 1 };
    for _attempt in 0..attempts {
        let mut name = [0; 64];
        let mut temp = [0; 64];
        #[cfg(windows)]
        stamp
            .copy(_attempt, Text(&mut name), Text(&mut temp))
            .ok()?;
        #[cfg(not(windows))]
        replay_names::random_copy(_id, Text(&mut name), Text(&mut temp)).ok()?;
        let mut dest = ptr::null_mut();
        // SAFETY: these bounded ASCII names are terminated and the live
        // directory token owns any successfully reserved stream.
        match unsafe {
            fc_reserve_replay_copy(token, name.as_ptr().cast(), temp.as_ptr().cast(), &mut dest)
        } {
            1 => return NonNull::new(dest),
            0 => continue,
            _ => return None,
        }
    }
    None
}

fn publish(source: NonNull<c_void>, marks: &[Mark], saved: Option<&mut Entry>) -> i32 {
    let mut id = 0;
    // SAFETY: prepare pins the root and supplies entropy where needed.
    // Finish consumes every token, even after a failed reservation.
    let token = unsafe { fc_prepare_replay_copy(CURRENT.as_ptr(), &mut id) };
    if token.is_null() {
        return FAILED;
    }
    let valid = reserve(token, id).is_some_and(|dest| {
        // SAFETY: the streams are independent. Annotation validates the
        // original and then the complete output before either handle closes.
        unsafe {
            Stream::borrow(source.as_ptr(), |src| {
                Stream::borrow(dest.as_ptr(), |dst| catalogue::annotate(src, dst, marks))
            })
        }
        .flatten()
        .flatten()
        .is_some()
    });
    let mut verify = ptr::null_mut();
    let mut snapshot = ReplayFile::identity(0, 0);
    let output = if saved.is_some() {
        &mut snapshot
    } else {
        ptr::null_mut()
    };
    // SAFETY: finish consumes the token even on cancellation. It may
    // return a separate read pin after reopening the published file.
    let result = unsafe { fc_finish_replay_copy(token, valid.into(), output, &mut verify) };
    if let Some(saved) = saved
        && result != FAILED
    {
        *saved = Entry::from(snapshot);
        if let Some(file) = NonNull::new(verify)
            && (!describe_and_close(file, saved) || saved.status != READY)
        {
            *saved = Entry::from(ReplayFile::identity(snapshot.volume, snapshot.file_id));
            return REFRESH;
        }
    }
    result
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    use core::slice;

    #[cfg(not(windows))]
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_delete(entry: *const Entry, pin: Handle) -> i32 {
        // SAFETY: the fixture supplies the snapshot alongside its open pin.
        unsafe {
            match entry.as_ref() {
                Some(e) => delete(&e.source, pin),
                None => fc_unlink_recording(ptr::null(), ptr::null(), pin),
            }
        }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_scan(
        context: Handle,
        visit: unsafe extern "C" fn(Handle, *const Entry, u32, u32, u32),
    ) -> u32 {
        let mut catalog = Catalog::try_new().expect("fixture catalog");
        scan(&mut catalog);
        let rows = catalog.entries();
        // SAFETY: the fixture borrows only the selected, initialized rows
        // and copies any individual snapshots it needs beyond this call.
        unsafe {
            visit(
                context,
                rows.as_ptr(),
                rows.len() as u32,
                catalog.omitted,
                catalog.errors,
            )
        };
        catalog.oversized
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_open(entry: *const Entry) -> Handle {
        // SAFETY: the fixture supplies one snapshot or null.
        unsafe { entry.as_ref() }
            .and_then(playable)
            .map_or(ptr::null_mut(), NonNull::as_ptr)
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_pin(entry: *const Entry) -> Handle {
        // SAFETY: the fixture supplies one snapshot or null.
        unsafe { entry.as_ref() }
            .and_then(|e| pin(&e.source))
            .map_or(ptr::null_mut(), NonNull::as_ptr)
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_save(
        entry: *const Entry,
        marks: *const Mark,
        count: u32,
        saved: *mut Entry,
    ) -> i32 {
        if entry.is_null() || marks.is_null() || !(1..=MARKS).contains(&(count as usize)) {
            return FAILED;
        }
        let mut result = Entry::from(ReplayFile::identity(0, 0));
        // SAFETY: the fixture lends this entry and an initialized edit
        // prefix. Publish to the optional output only after success.
        unsafe {
            let status = save(
                &*entry,
                slice::from_raw_parts(marks, count as usize),
                (!saved.is_null()).then_some(&mut result),
            );
            if status != FAILED && !saved.is_null() {
                saved.write(result);
            }
            status
        }
    }
}
