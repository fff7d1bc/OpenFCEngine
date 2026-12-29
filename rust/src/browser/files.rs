//! A pin protects the selected file against automatic cleanup. Hold it
//! through validation, playback and publication. Delete consumes that pin
//! even if the operating system refuses the request.
#[cfg(not(feature = "module-tests"))]
use crate::maps_ffi::chooser::fc_custom_find_name;
#[cfg(any(not(feature = "module-tests"), windows))]
use crate::replay_ffi::catalogue::fc_replay_inspect;
use crate::{
    replay::{Details, catalogue::Entry, pause::Edits},
    replay_ffi::catalogue::Catalog,
};
#[cfg(feature = "module-tests")]
use core::ffi::c_char;
use core::{
    ffi::{CStr, c_void},
    ptr::NonNull,
};

unsafe extern "C" {
    fn calloc(count: usize, size: usize) -> *mut c_void;
    fn free(ptr: *mut c_void);
    fn fclose(file: *mut c_void) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_mainmenu_take_replays() -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_watching() -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_frontend_blur();
    #[cfg(feature = "module-tests")]
    fn fc_district_label(campaign: i32, slot: u32) -> *const c_char;
    #[cfg(feature = "module-tests")]
    fn fc_replay_scan(catalog: *mut Catalog);
    #[cfg(feature = "module-tests")]
    fn fc_replay_pin(entry: *const Entry) -> *mut c_void;
    #[cfg(feature = "module-tests")]
    fn fc_replay_delete(entry: *const Entry, pin: *mut c_void) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_replay_save(
        entry: *const Entry,
        marks: *const crate::replay::Mark,
        count: u32,
        saved: *mut Entry,
    ) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_watch_launch(
        entry: *const Entry,
        details: *const Details,
        selected: u32,
        edits: *mut Edits,
    ) -> i32;

    #[cfg(feature = "module-tests")]
    fn fc_custom_find_name(sha: *const c_char, out: *mut c_char, cap: usize) -> u32;
    #[cfg(all(feature = "module-tests", not(windows)))]
    #[link_name = "synthetic_inspect"]
    fn fc_replay_inspect(file: *mut c_void, entry: *const Entry, out: *mut Details) -> i32;
}

pub(super) fn requested() -> bool {
    #[cfg(not(feature = "module-tests"))]
    let requested = crate::mainmenu_ffi::take();
    #[cfg(feature = "module-tests")]
    // SAFETY: the fixture supplies the menu selection for this visit.
    let requested = unsafe { fc_mainmenu_take_replays() };
    if requested == 0 {
        return false;
    }
    #[cfg(not(feature = "module-tests"))]
    let active = crate::viewer::session::watching();
    #[cfg(feature = "module-tests")]
    let active = unsafe { fc_watching() != 0 };
    !active && !crate::input_ffi::closing()
}
pub(super) fn blur() {
    #[cfg(not(feature = "module-tests"))]
    crate::mainmenu_ffi::blur();
    #[cfg(feature = "module-tests")]
    // SAFETY: the fixture owns the frontend while the viewer returns.
    unsafe {
        fc_frontend_blur()
    }
}
pub(super) fn closing() -> bool {
    crate::input_ffi::closing()
}

pub(super) fn district(e: &Entry) -> &'static CStr {
    #[cfg(not(feature = "module-tests"))]
    return crate::mainmenu::district::label(e.mode != 0, e.slot as usize);
    #[cfg(feature = "module-tests")]
    // SAFETY: the fixture returns a static, terminated label.
    unsafe {
        CStr::from_ptr(fc_district_label(e.mode as i32, e.slot))
    }
}

pub(super) fn custom(e: &Entry, out: &mut [u8; 64]) -> u32 {
    if e.custom == 0 || !e.sha.contains(&0) {
        return 0;
    }
    // SAFETY: a catalogued digest is terminated in the fixed field.
    // The local output is separate and has room for a final zero.
    unsafe { fc_custom_find_name(e.sha.as_ptr().cast(), out.as_mut_ptr().cast(), out.len()) }
}

pub(super) fn with_catalog(visit: impl FnOnce(&mut Catalog)) -> bool {
    // SAFETY: the large catalog uses the system allocator. Its counters
    // start at zero and the entries are uninitialized until a scan.
    unsafe {
        let Some(mut p) = NonNull::new(calloc(1, size_of::<Catalog>()).cast::<Catalog>()) else {
            return false;
        };
        visit(p.as_mut());
        free(p.as_ptr().cast());
    }
    true
}
pub(super) fn scan(catalog: &mut Catalog) {
    #[cfg(not(feature = "module-tests"))]
    crate::replay_ffi::library::scan(catalog);
    #[cfg(feature = "module-tests")]
    // SAFETY: the fixture initializes the indicated prefix.
    unsafe {
        fc_replay_scan(catalog);
    }
}
pub(super) fn entries(catalog: &Catalog) -> &[Entry] {
    // SAFETY: each scan initializes exactly this prefix. No mutable
    // access to the snapshot survives a rescan.
    let used = catalog.entries.len().min(catalog.count as usize);
    unsafe { core::slice::from_raw_parts(catalog.entries.as_ptr().cast(), used) }
}

pub(super) struct Pin<'a> {
    entry: &'a Entry,
    file: NonNull<c_void>,
}
impl<'a> Pin<'a> {
    pub(super) fn open(entry: &'a Entry) -> Option<Self> {
        #[cfg(not(feature = "module-tests"))]
        let file = crate::replay_ffi::library::pin(entry)?;
        #[cfg(feature = "module-tests")]
        // SAFETY: the fixture returns either a new stream or null.
        let file = NonNull::new(unsafe { fc_replay_pin(entry) })?;
        Some(Self { entry, file })
    }

    pub(super) fn inspect(&mut self, details: &mut Details) -> bool {
        // SAFETY: this pin owns the stream throughout the read.
        unsafe { fc_replay_inspect(self.file.as_ptr(), self.entry, details) != 0 }
    }

    pub(super) fn delete(self) -> i32 {
        let owned = core::mem::ManuallyDrop::new(self);
        // SAFETY: deletion takes ownership of the stream once, on all paths.
        #[cfg(feature = "module-tests")]
        unsafe {
            fc_replay_delete(owned.entry, owned.file.as_ptr())
        }
        #[cfg(all(not(windows), not(feature = "module-tests")))]
        unsafe {
            crate::replay_ffi::library::delete(owned.entry, owned.file.as_ptr())
        }
        #[cfg(all(windows, not(feature = "module-tests")))]
        unsafe {
            crate::retention_ffi::delete(owned.entry, owned.file.as_ptr())
        }
    }
}
impl Drop for Pin<'_> {
    fn drop(&mut self) {
        // SAFETY: consuming delete bypasses Drop. All other visits close here.
        unsafe {
            fclose(self.file.as_ptr());
        }
    }
}
pub(super) fn publish(e: &Entry, edits: &Edits, saved: &mut Entry) -> i32 {
    #[cfg(not(feature = "module-tests"))]
    {
        let Some(marks) = edits.marks.get(..edits.count as usize) else {
            return 0;
        };
        crate::replay_ffi::library::save(e, marks, Some(saved))
    }
    #[cfg(feature = "module-tests")]
    // SAFETY: the probe observes the original and the independent output.
    unsafe {
        fc_replay_save(e, edits.marks.as_ptr(), edits.count, saved)
    }
}
pub(super) fn launch(e: &Entry, d: &Details, selected: u32, edits: &mut Edits) -> i32 {
    #[cfg(not(feature = "module-tests"))]
    {
        crate::viewer::launch(e, d, selected, edits)
    }
    #[cfg(feature = "module-tests")]
    // SAFETY: the child receives a copy. Edits are returned before this
    // call releases the snapshot and the browser's read pin.
    unsafe {
        fc_watch_launch(e, d, selected, edits)
    }
}

#[cfg(all(windows, not(feature = "module-tests")))]
pub(super) use crate::retention_ffi::{keep, limit, set_limit, tracked};
#[cfg(all(windows, feature = "module-tests"))]
unsafe extern "C" {
    fn fc_retention_tracked(e: *const Entry) -> i32;
    fn fc_retention_keep(e: *const Entry) -> i32;
    fn fc_retention_limit() -> u32;
    fn fc_retention_set(limit: u32) -> i32;
}
#[cfg(all(windows, feature = "module-tests"))]
pub(super) fn tracked(e: &Entry) -> i32 {
    // SAFETY: the ledger only reads the selected file identity.
    unsafe { fc_retention_tracked(e) }
}
#[cfg(not(windows))]
pub(super) fn tracked(_: &Entry) -> i32 {
    0
}

#[cfg(all(windows, feature = "module-tests"))]
pub(super) fn keep(e: &Entry) -> bool {
    // SAFETY: the browser has confirmed this selection.
    unsafe { fc_retention_keep(e) != 0 }
}
#[cfg(all(windows, feature = "module-tests"))]
pub(super) fn limit() -> u32 {
    // SAFETY: the ledger returns a value or its busy sentinel.
    unsafe { fc_retention_limit() }
}
#[cfg(all(windows, feature = "module-tests"))]
pub(super) fn set_limit(limit: u32) -> bool {
    // SAFETY: the storage panel passes only a supported, confirmed choice.
    unsafe { fc_retention_set(limit) != 0 }
}
