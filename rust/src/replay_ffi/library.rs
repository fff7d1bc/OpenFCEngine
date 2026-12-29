//! The browser keeps an ordered snapshot, never a borrowed directory or
//! stream. The native adapter owns each temporary file through publication
//! and checks the exact file identity each time a snapshot is reopened.
use crate::{
    replay::{
        MARKS, Mark,
        catalogue::{CURRENT, Entry, FOLDERS, READY},
    },
    replay_ffi::catalogue::{self, Catalog},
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
        catalog: *mut Catalog,
        folders: *const *const c_char,
        index: unsafe extern "C" fn(*mut Catalog, *const Entry),
        read: unsafe extern "C" fn(*mut Catalog, Handle),
    );
    fn fc_pin_recording(roots: Handle, folder: *const c_char, entry: *mut Entry) -> Handle;
    #[cfg(not(windows))]
    fn fc_unlink_recording(folder: *const c_char, entry: *const Entry, pin: Handle) -> i32;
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
        saved: *mut Entry,
        verify: *mut Handle,
    ) -> i32;
    fn fclose(file: Handle) -> i32;
}

/// Incomplete and damaged entries can be selected for manual removal.
pub(crate) fn pin(entry: &Entry) -> Option<NonNull<c_void>> {
    let folder = entry.folder()?;
    let mut snapshot = *entry;
    // SAFETY: null roots request an independent reopen by identity.
    NonNull::new(unsafe { fc_pin_recording(ptr::null_mut(), folder.as_ptr(), &mut snapshot) })
}
pub(crate) fn playable(entry: &Entry) -> Option<NonNull<c_void>> {
    if entry.status != READY || entry.size == 0 {
        return None;
    }
    pin(entry)
}

#[cfg(not(windows))]
pub(crate) unsafe fn delete(entry: &Entry, pin: Handle) -> i32 {
    // SAFETY: the native operation always consumes this read pin, even
    // when an unknown directory index prevents a reopen.
    let folder = entry.folder().map_or(ptr::null(), |name| name.as_ptr());
    unsafe { fc_unlink_recording(folder, entry, pin) }
}

fn describe_and_close(file: NonNull<c_void>, entry: &mut Entry) -> bool {
    entry.label();
    // SAFETY: the adapter transferred one read stream with a known size.
    // The borrow ends before close. Even a damaged header keeps this row.
    unsafe {
        Stream::borrow(file.as_ptr(), |f| catalogue::describe(f, entry, false));
        fclose(file.as_ptr()) == 0
    }
}

unsafe extern "C" fn inspect_entries(catalog: *mut Catalog, roots: Handle) {
    // SAFETY: the adapter gives the snapshot back exactly once with the
    // directories still pinned. Only fc_index_replay initialized its rows.
    let catalog = unsafe { &mut *catalog };
    let mut kept = 0;
    for index in 0..catalog.count as usize {
        // SAFETY: this is the initialized prefix. Compaction never
        // writes past the row being examined.
        let mut entry = unsafe { catalog.entries[index].assume_init() };
        let folder = entry.folder().expect("only indexed rows are inspected");
        // SAFETY: roots belongs to this synchronous scan only. On
        // Windows it lets the native adapter discover the file id.
        let raw = unsafe { fc_pin_recording(roots, folder.as_ptr(), &mut entry) };
        let Some(file) = NonNull::new(raw) else {
            catalog.errors = catalog.errors.wrapping_add(1);
            continue;
        };
        describe_and_close(file, &mut entry);
        catalog.entries[kept].write(entry);
        kept += 1;
    }
    catalog.count = kept as u32;
}

pub(crate) fn scan(catalog: &mut Catalog) {
    catalog.count = 0;
    catalog.omitted = 0;
    catalog.errors = 0;
    let folders = FOLDERS.map(|name| name.as_ptr());
    // SAFETY: the adapter enumerates both roots into this table, then
    // calls inspect_entries while those handles are valid.
    unsafe {
        fc_enumerate_replays(
            catalog,
            folders.as_ptr(),
            catalogue::fc_index_replay,
            inspect_entries,
        )
    };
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

fn publish(source: NonNull<c_void>, marks: &[Mark], mut saved: Option<&mut Entry>) -> i32 {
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
    let output = saved.as_deref_mut().map_or(ptr::null_mut(), ptr::from_mut);
    // SAFETY: finish consumes the token even on cancellation. It may
    // return a separate read pin after reopening the published file.
    let result = unsafe { fc_finish_replay_copy(token, valid.into(), output, &mut verify) };
    if let Some(file) = NonNull::new(verify) {
        let snapshot = saved.expect("a reopen requires a requested snapshot");
        if !describe_and_close(file, snapshot) || snapshot.status != READY {
            *snapshot = Entry::identity(snapshot.volume, snapshot.file_id);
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
                Some(e) => delete(e, pin),
                None => fc_unlink_recording(ptr::null(), entry, pin),
            }
        }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_replay_scan(catalog: *mut Catalog) {
        // SAFETY: C may provide fresh storage. Initialize the counters
        // before taking a reference. Entries are MaybeUninit slots.
        unsafe {
            ptr::addr_of_mut!((*catalog).count).write(0);
            ptr::addr_of_mut!((*catalog).omitted).write(0);
            ptr::addr_of_mut!((*catalog).errors).write(0);
            scan(&mut *catalog);
        }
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
            .and_then(pin)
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
        let mut result = Entry::identity(0, 0);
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
