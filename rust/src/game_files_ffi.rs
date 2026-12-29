//! The game thread opens and closes game files. A successful archive open
//! increments the live count before notifying the visit observer.
pub(crate) mod archive;
pub(crate) mod paths;

use crate::game_files::Path;
#[cfg(not(feature = "module-tests"))]
use crate::maps_ffi::chooser::{fc_custom_digest, fc_custom_open};
use core::{
    ffi::{CStr, c_void},
    ptr::NonNull,
    sync::atomic::{AtomicU32, Ordering},
};

static OPEN: AtomicU32 = AtomicU32::new(0);

unsafe extern "C" {
    fn fc_game_fdopen(descriptor: i32) -> *mut c_void;

    #[cfg(feature = "module-tests")]
    fn fc_custom_digest(name: *const core::ffi::c_char) -> *const core::ffi::c_char;
    #[cfg(feature = "module-tests")]
    fn fc_custom_open() -> i32;
}

pub struct File(NonNull<c_void>);
// SAFETY: the owner transfers exclusive read access to a worker under
// the archive protocol. Open, close and visit callbacks stay on the main thread.
unsafe impl Send for File {}

impl Drop for File {
    fn drop(&mut self) {
        // SAFETY: one owner per successful open. The archive closes only
        // after any outstanding request finishes.
        unsafe { paths::fclose(self.0.as_ptr()) };
        OPEN.fetch_sub(1, Ordering::Relaxed);
    }
}

pub fn open_count() -> u32 {
    OPEN.load(Ordering::Relaxed)
}

pub fn open(name: &CStr) -> Option<File> {
    let path = Path::new(name)?;
    let selection = path.archive();
    let raw = if let Some((archive,true))=selection
        // SAFETY: the picker consumes a static, terminated archive name.
        && !unsafe {fc_custom_digest(archive.as_ptr())}.is_null()
    {
        // An identity mismatch while reopening a pinned map must never
        // fall back to the original archive. The native adapter owns the
        // descriptor as soon as the picker releases it.
        let file = unsafe { fc_game_fdopen(fc_custom_open()) };
        crate::log!(
            "custom open archive={} ok={}",
            archive.to_str().unwrap(),
            i32::from(!file.is_null())
        );
        file
    } else {
        let physical = paths::resolve(&path)?;
        // SAFETY: resolution returned one terminated physical name. Both
        // paths and streams use the same C runtime as the directory adapter.
        let file = unsafe { paths::fopen(physical.as_ptr().cast(), c"rb".as_ptr()) };
        if !file.is_null() {
            crate::log!("game file=./{} ok", path.name().to_string_lossy());
        }
        file
    };
    let file = File(NonNull::new(raw)?);
    OPEN.fetch_add(1, Ordering::Relaxed);
    if let Some((archive, _)) = selection {
        // SAFETY: the canonical name is static, including across nested
        // resource reads initiated by the visit notification.
        crate::lifecycle::archive(archive);
    }
    Some(file)
}

/// The observer may clear or reuse the same record during a successful
/// open. Copy the name before notifying it.
pub fn exists(r: crate::records::Records<'_>, key: u32) -> bool {
    let mut buffer = [0; crate::game_files::CAPACITY];
    let length = buffer.len().min(r.remaining(key) as usize);
    r.read_bytes(key, &mut buffer[..length]);
    CStr::from_bytes_until_nul(&buffer[..length]).is_ok_and(|name| open(name).is_some())
}

#[cfg(not(feature = "module-tests"))]
pub(crate) use self::{File as Input, open as input};
#[cfg(feature = "module-tests")]
mod module_tests;
#[cfg(feature = "module-tests")]
pub(crate) use module_tests::{Input, input};

impl File {
    pub fn as_ptr(&self) -> *mut c_void {
        self.0.as_ptr()
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_game_files_open() -> u32 {
    open_count()
}
